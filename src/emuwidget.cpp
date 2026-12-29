#include <qmath.h>
#include "emuwidget.h"
#include "core.h"
#include "filters.h"
#include <QPainter>
#include <QPainterPath>
#include <QKeyEvent>
#include <QTouchEvent>
#include <QMouseEvent>
#include <QSettings>
#include <QFile>
#include <QKeySequence>
#ifdef SYMBIAN_BUILD
#include <coecntrl.h>
#include <w32std.h>
#endif
#include <QStringList>
#ifdef NPSX_GL
#include <QGLWidget>
#include <QGLFormat>
#include <QPaintEngine>
#include <QTimer>
#include "prof.h"
#include <QVector>
#ifdef QT_OPENGL_ES_2
#include <GLES2/gl2.h>
#define NPSX_GLRAW 1      // jalur OpenGL ES 2.0 langsung (tanpa paint engine Qt)
#ifdef NPSX_EGL
#include <EGL/egl.h>      // konteks + permukaan EGL milik sendiri (konteks QGLWidget tidak pernah aktif di Symbian)
#endif
#else
#undef NPSX_EGL
#endif
#endif

extern "C" void npsx_audio_set_stretch(int on);   // symbian_audio.cpp
void npsx_log(const char* fmt, ...);   // core.cpp
void npsx_log_enable(bool on);

#ifdef NPSX_GL
// Diagnosis: OR dari 256 piksel contoh frame. 0 berarti frame dari core memang hitam (bukan masalah GL).
static bool g_gl565 = true, g_gl565ok = false;   // unggah video RGB565 langsung (tanpa konversi CPU); otomatis mati bila tekstur terbaca hitam
static quint32 npsxSample(const QImage& im) {
    if (im.isNull()) return 0;
    quint32 acc = 0;
    for (int j = 0; j < 16; ++j) {
        const uchar* line = im.scanLine(im.height() * j / 16);
        for (int i = 0; i < 16; ++i) {
            const int x = im.width() * i / 16;
            if (im.format() == QImage::Format_RGB16) acc |= ((const quint16*)line)[x];
            else acc |= ((const quint32*)line)[x] & 0x00FFFFFFu;
        }
    }
    return acc;
}

// Permukaan OpenGL ES di atas EmuWidget. Jalur utama (NPSX_GLRAW, OpenGL ES 2.0 langsung): video dan lapisan UI
// (tombol, FPS, menu - digambar di gambar raster biasa) diunggah sebagai tekstur dan digambar sebagai dua segi empat
// oleh GPU. Paint engine OpenGL milik Qt TIDAK dipakai (crash di Symbian). Input dilempar balik ke EmuWidget.
#ifdef NPSX_EGL
// Display/konteks EGL dipakai bersama oleh semua GlSurface (tidak dibongkar saat permukaan dibuang) supaya pindah
// mode GPU <-> CPU berkali-kali tidak membongkar/membuat ulang konteks (percobaan kedua sebelumnya macet).
static EGLDisplay g_eglDpy = EGL_NO_DISPLAY; static EGLContext g_eglCtx = EGL_NO_CONTEXT; static EGLConfig g_eglCfg = 0;
class GlSurface : public QWidget {
#else
class GlSurface : public QGLWidget {
#endif
public:
    #ifdef NPSX_EGL
    GlSurface(EmuWidget* emu, const QGLFormat&) : QWidget(emu), m_emu(emu) {
        m_dpy = EGL_NO_DISPLAY; m_surf = EGL_NO_SURFACE; m_ctx = EGL_NO_CONTEXT; m_cfg = 0; m_sw = m_sh = 0; m_glInit = false; m_bound = false; m_bindFailed = false; m_swaps = 0; m_rebuilds = 0; m_good = 0; m_retry = false; m_shared = false; m_down = false; m_rebuildSent = false; m_okSwaps = 0; m_linV = m_linU = -1; m_ovBox = QRect(); m_ovY0 = 0; m_ovY1 = -1;
        setAttribute(Qt::WA_NativeWindow); setAttribute(Qt::WA_PaintOnScreen); setAttribute(Qt::WA_NoSystemBackground);
        setAttribute(Qt::WA_OpaquePaintEvent);
#else
    GlSurface(EmuWidget* emu, const QGLFormat& fmt) : QGLWidget(fmt, emu), m_emu(emu) {
#endif
#ifdef NPSX_GLRAW
        m_prog = 0; m_texV = 0; m_texU = 0; m_uTex = m_uSwap = m_uOpq = 0; m_ok = false; m_failSent = false;
        m_texM = 0; m_fx[0] = m_fx[1] = 0; m_uScan = m_uMask = -1; m_maskH = m_maskSrc = m_maskLvl = 0; m_vs = -1;
        m_vw = m_vh = m_vfmt = 0; m_uw = m_uh = m_ufmt = 0; m_sig = 0; m_n = 0;
#endif
        setAttribute(Qt::WA_AcceptTouchEvents);
        setAutoFillBackground(false);
        setFocusPolicy(Qt::NoFocus);
    }
protected:
    bool event(QEvent* e) {
        switch (e->type()) {
        case QEvent::MouseButtonPress: case QEvent::MouseMove: case QEvent::MouseButtonRelease:
        case QEvent::TouchBegin: case QEvent::TouchUpdate: case QEvent::TouchEnd:
            return m_emu->event(e);                 // permukaan ini menutupi seluruh EmuWidget (koordinat sama)
        default: break;
        }
        
#ifdef NPSX_EGL
        return QWidget::event(e);
#else
        return QGLWidget::event(e);
#endif
    }

#ifdef NPSX_EGL
public:
    bool isValid() const { return true; }
    QPaintEngine* paintEngine() const { return 0; }
    int okSwaps() const { return m_okSwaps; }
    // Bongkar semua sumber daya EGL/GL SECARA TUNTAS dan SEKARANG (idempoten). Permukaan jendela EGL yang tidak dihancurkan
    // sebelum jendela asli (RWindow) ditutup membuat window server Symbian macet: layar daftar game tidak bisa digeser lagi.
    // dropCtx = true: konteks bersama juga dibuang, supaya permukaan berikutnya memakai konteks yang benar-benar baru.
    void shutdown(bool dropCtx) {
        if (m_down) return;
        m_down = true;
        dropCtx = true;   // log: konteks bekas pakai selalu rusak di Broadcom (shader gagal id=0) -> selalu buat konteks baru
        if (m_dpy != EGL_NO_DISPLAY) {
            EGLint cid = 0;
            const bool alive = (m_ctx != EGL_NO_CONTEXT) && eglQueryContext(m_dpy, m_ctx, EGL_CONFIG_ID, &cid);
            if (alive) {
                if (m_glInit && m_ok && m_surf != EGL_NO_SURFACE && eglMakeCurrent(m_dpy, m_surf, m_surf, m_ctx)) {
                    if (m_texV) glDeleteTextures(1, &m_texV);
                    if (m_texU) glDeleteTextures(1, &m_texU);
                    if (m_texM) glDeleteTextures(1, &m_texM);
                    if (m_prog) glDeleteProgram(m_prog);
                    for (int i = 0; i < 2; ++i) if (m_fx[i]) glDeleteProgram(m_fx[i]);
                }
                eglMakeCurrent(m_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
                if (m_surf != EGL_NO_SURFACE) eglDestroySurface(m_dpy, m_surf);
                if (dropCtx) eglDestroyContext(m_dpy, m_ctx);
            }
            // display/konteks sudah mati (permukaannya ikut hilang bersama display), atau sengaja dibuang: lupakan yang bersama
            if (!alive || dropCtx) { g_eglDpy = EGL_NO_DISPLAY; g_eglCtx = EGL_NO_CONTEXT; g_eglCfg = 0; }
        }
        m_dpy = EGL_NO_DISPLAY; m_surf = EGL_NO_SURFACE; m_ctx = EGL_NO_CONTEXT; m_cfg = 0; m_sw = m_sh = 0;
        m_glInit = false; m_bound = false; m_ok = false;
        m_prog = m_texV = m_texU = m_texM = 0;
    }
    ~GlSurface() { shutdown(false); }
protected:
    void fail() {
        if (m_failSent) return;
        m_failSent = true;
        npsx_log("GL raw: tidak berfungsi, kembali ke mode CPU");
        QMetaObject::invokeMethod(m_emu, "glFailed", Qt::QueuedConnection);
    }
    // EGL hilang di tengah jalan (driver Broadcom/Symbian bisa mematikan display, err 0x3001): bongkar semuanya dengan benar
    // (permukaan + konteks), lalu minta EmuWidget membuat permukaan BARU dengan jendela asli baru. Memakai ulang jendela lama
    // sambil permukaan lamanya masih menempel membuat layar putih lalu aplikasi keluar sendiri.
    bool recoverEgl(const char* why, EGLint err) {
        ++m_rebuilds;
        npsx_log("EGL: hilang (%s err=0x%x) setelah %d frame baik, minta bangun ulang #%d", why, (unsigned)err, m_good, m_rebuilds);
        m_good = 0;
        shutdown(true);
        if (!m_rebuildSent) { m_rebuildSent = true; QMetaObject::invokeMethod(m_emu, "glRebuild", Qt::QueuedConnection); }
        return true;
    }
    bool ensureEgl() {
        if (m_down) { m_retry = true; return false; }
        if (m_dpy == EGL_NO_DISPLAY) {
            EGLint cid = 0;
            if (g_eglCtx != EGL_NO_CONTEXT && !eglQueryContext(g_eglDpy, g_eglCtx, EGL_CONFIG_ID, &cid)) {
                npsx_log("EGL: konteks lama sudah mati, dibuang");
                g_eglDpy = EGL_NO_DISPLAY; g_eglCtx = EGL_NO_CONTEXT; g_eglCfg = 0;
            }
            if (g_eglCtx != EGL_NO_CONTEXT) {
                m_dpy = g_eglDpy; m_cfg = g_eglCfg; m_ctx = g_eglCtx; m_shared = true;
                npsx_log("EGL: memakai konteks yang sudah ada");
            } else {
                m_shared = false;
                m_dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
                EGLint maj = 0, mnr = 0;
                if (m_dpy == EGL_NO_DISPLAY || !eglInitialize(m_dpy, &maj, &mnr)) { npsx_log("EGL: display/initialize gagal err=0x%x", (unsigned)eglGetError()); m_dpy = EGL_NO_DISPLAY; return false; }
                eglBindAPI(EGL_OPENGL_ES_API);
                const EGLint ca[] = { EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
                                      EGL_RED_SIZE, 5, EGL_GREEN_SIZE, 6, EGL_BLUE_SIZE, 5, EGL_NONE };
                EGLint n = 0;
                if (!eglChooseConfig(m_dpy, ca, &m_cfg, 1, &n) || n < 1) { npsx_log("EGL: config ES2 tidak ada err=0x%x n=%d", (unsigned)eglGetError(), (int)n); return false; }
                const EGLint xa[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
                m_ctx = eglCreateContext(m_dpy, m_cfg, EGL_NO_CONTEXT, xa);
                if (m_ctx == EGL_NO_CONTEXT) { npsx_log("EGL: eglCreateContext gagal err=0x%x", (unsigned)eglGetError()); return false; }
                g_eglDpy = m_dpy; g_eglCfg = m_cfg; g_eglCtx = m_ctx;
                npsx_log("EGL: display %d.%d, konteks ES2 dibuat", (int)maj, (int)mnr);
            }
        }
        if (m_surf == EGL_NO_SURFACE || m_sw != width() || m_sh != height()) {
            eglMakeCurrent(m_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
            m_bound = false;
            if (m_surf != EGL_NO_SURFACE) { eglDestroySurface(m_dpy, m_surf); m_surf = EGL_NO_SURFACE; }
#ifdef SYMBIAN_BUILD
            CCoeControl* ctl = reinterpret_cast<CCoeControl*>(winId());
            RWindow* rw = ctl ? static_cast<RWindow*>(ctl->DrawableWindow()) : 0;
            m_surf = rw ? eglCreateWindowSurface(m_dpy, m_cfg, (EGLNativeWindowType)rw, 0) : EGL_NO_SURFACE;
#endif
            if (m_surf == EGL_NO_SURFACE) { npsx_log("EGL: permukaan jendela gagal err=0x%x", (unsigned)eglGetError()); return false; }
            m_sw = width(); m_sh = height();
            npsx_log("EGL: permukaan jendela %dx%d dibuat", m_sw, m_sh);
        }
        // Hanya ikat bila belum terikat atau konteks berganti. (Versi sebelumnya membandingkan permukaan aktif tiap frame
        // dan eglMakeCurrent gagal 0x3001 di frame ke-3 pada driver Broadcom.)
        if (!m_bound || eglGetCurrentContext() != m_ctx) {
            bool ok = eglMakeCurrent(m_dpy, m_surf, m_surf, m_ctx) != EGL_FALSE;
            if (!ok) {
                const EGLint e = eglGetError();
                npsx_log("EGL: eglMakeCurrent gagal err=0x%x (bound=%d cur=%d)", (unsigned)e, (int)m_bound, (int)(eglGetCurrentContext() == m_ctx));
                // Konteks/permukaan lama tidak bisa diselamatkan: bangun ulang semuanya lalu coba lagi di frame berikutnya.
                recoverEgl("makecurrent", e);
                m_retry = true;
                return false;   // m_retry = bukan kegagalan permanen (lihat paintEvent)
            }
            m_vs = -1;   // terapkan ulang vsync setelah ikat konteks
            m_bound = true;
        }
        if (!m_glInit) {
            m_glInit = true; initializeGL();
            // Konteks bekas pakai kelihatan "aktif" tapi semua panggilan GL mati (shader gagal, vendor kosong): buat konteks baru.
            if (!m_ok && m_shared && recoverEgl("konteks lama mati", 0)) {
                m_retry = true;
                return false;
            }
        }
        return true;
    }
    void paintEvent(QPaintEvent*) {
        if (m_failSent || m_down) return;
        if (!ensureEgl()) { if (m_retry) m_retry = false; else fail(); return; }
        { const int want = m_emu->m_vsync ? 1 : 0;   // Vsync ON/OFF dari menu CPU (OFF = tidak menunggu layar, bisa tearing)
          if (m_vs != want) { eglSwapInterval(m_dpy, want); m_vs = want; npsx_log("EGL: eglSwapInterval(%d) err=0x%x", want, (unsigned)eglGetError()); } }   // sedang membangun ulang: tunggu repaint berikutnya
        { ProfScope prof(PROF_DRAW); paintGL(); }
        if (m_ok) {
            EGLBoolean sw;
            { ProfScope prof(PROF_SWAP); sw = eglSwapBuffers(m_dpy, m_surf); }
            const EGLint se = sw ? EGL_SUCCESS : eglGetError();
            if (m_swaps < 3 || !sw) npsx_log("EGL: swap #%d %s err=0x%x", m_swaps + 1, sw ? "ok" : "GAGAL", (unsigned)se);
            ++m_swaps;
            if (!sw) {
                recoverEgl("swap", se);
            } else { ++m_okSwaps; if (++m_good == 300) m_rebuilds = 0; }
        }
    }
    void resizeEvent(QResizeEvent*) { update(); }
#endif
#ifdef NPSX_GLRAW
    static GLuint compileSh(GLenum type, const char* src) {
        GLuint sh = glCreateShader(type);
        glShaderSource(sh, 1, &src, 0);
        glCompileShader(sh);
        GLint ok = 0; glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
        if (!ok) { char buf[256]; GLsizei n = 0; buf[0] = 0; glGetShaderInfoLog(sh, 255, &n, buf); buf[n > 0 && n < 256 ? n : 0] = 0; npsx_log("GL shader gagal (id=%u): %s", (unsigned)sh, buf); }
        return sh;
    }
    // Shader tambahan hanya untuk gambar game. Mengembalikan 0 bila gagal (dipakai shader biasa).
    static GLuint buildFx(const char* vs, const char* body) {
        const char* head = "#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#else\nprecision mediump float;\n#endif\n"
                           "varying vec2 v_uv; uniform sampler2D u_tex; uniform float u_swap; uniform vec2 u_size; uniform vec2 u_scale;\n";
        const QByteArray src = QByteArray(head) + body;
        GLuint v = compileSh(GL_VERTEX_SHADER, vs), f = compileSh(GL_FRAGMENT_SHADER, src.constData());
        GLuint p = glCreateProgram();
        glAttachShader(p, v); glAttachShader(p, f);
        glBindAttribLocation(p, 0, "a_pos"); glBindAttribLocation(p, 1, "a_uv");
        glLinkProgram(p);
        glDeleteShader(v); glDeleteShader(f);
        GLint ok = 0; glGetProgramiv(p, GL_LINK_STATUS, &ok);
        if (!ok) { npsx_log("GL shader filter gagal"); glDeleteProgram(p); return 0; }
        return p;
    }
    void initializeGL() {
        npsx_log("GL raw: initializeGL");
        m_spr.clear();   // konteks baru: id tekstur lama tidak berlaku
        // Di Symbian konteks Qt belum aktif saat initializeGL dipanggil (log: current=0) sehingga semua gl* tidak berefek.
#ifndef NPSX_EGL
        {   // diagnosis konteks: apakah konteks Qt benar-benar OpenGL ES 2.0 dan sedang aktif?
            const QGLContext* cx = context();
            const QGLFormat::OpenGLVersionFlags vf = QGLFormat::openGLVersionFlags();
            npsx_log("GL ctx: valid=%d current=%d verFlags=0x%x ES2=%d ES1.1=%d ES1.0=%d", cx ? (int)cx->isValid() : -1,
                     (int)(QGLContext::currentContext() == cx), (unsigned)vf,
                     (int)!!(vf & QGLFormat::OpenGL_ES_Version_2_0), (int)!!(vf & QGLFormat::OpenGL_ES_Common_Version_1_1),
                     (int)!!(vf & QGLFormat::OpenGL_ES_CommonLite_Version_1_1));
            const char* ver = (const char*)glGetString(GL_VERSION);
            npsx_log("GL ctx: GL_VERSION=%s", ver ? ver : "(null)");
        }
#endif
        const char* vs = "attribute vec2 a_pos; attribute vec2 a_uv; varying vec2 v_uv;\n"
                         "void main() { gl_Position = vec4(a_pos, 0.0, 1.0); v_uv = a_uv; }\n";
        const char* fs = "precision mediump float; varying vec2 v_uv; uniform sampler2D u_tex; uniform sampler2D u_mask; uniform float u_swap; uniform float u_opq; uniform float u_scan;\n"
                         "void main() { vec4 c = texture2D(u_tex, v_uv); if (u_swap > 0.5) c = c.bgra; if (u_opq > 0.5) c.a = 1.0;\n"
                         "  if (u_scan > 0.5) c.rgb *= texture2D(u_mask, vec2(0.5, v_uv.y)).r; gl_FragColor = c; }\n";
        GLuint v = compileSh(GL_VERTEX_SHADER, vs), f = compileSh(GL_FRAGMENT_SHADER, fs);
        m_prog = glCreateProgram();
        glAttachShader(m_prog, v); glAttachShader(m_prog, f);
        glBindAttribLocation(m_prog, 0, "a_pos"); glBindAttribLocation(m_prog, 1, "a_uv");
        glLinkProgram(m_prog);
        GLint ok = 0; glGetProgramiv(m_prog, GL_LINK_STATUS, &ok);
        if (!ok) { char buf[256]; GLsizei n = 0; glGetProgramInfoLog(m_prog, 255, &n, buf); buf[n] = 0; npsx_log("GL link gagal: %s", buf); }
        m_uTex = glGetUniformLocation(m_prog, "u_tex"); m_uSwap = glGetUniformLocation(m_prog, "u_swap"); m_uOpq = glGetUniformLocation(m_prog, "u_opq");
        m_uScan = glGetUniformLocation(m_prog, "u_scan"); m_uMask = glGetUniformLocation(m_prog, "u_mask");
        // Sharp Bilinear: piksel tetap tajam, hanya tepi antar-piksel yang dihaluskan.
        m_fx[0] = buildFx(vs,
            "void main() { vec2 t = v_uv * u_size; vec2 f = fract(t) - 0.5; vec2 r = 0.5 - 0.5 / u_scale;\n"
            "  vec2 m = (f - clamp(f, -r, r)) * u_scale + 0.5;\n"
            "  vec4 c = texture2D(u_tex, (floor(t) + m) / u_size); if (u_swap > 0.5) c = c.bgra; gl_FragColor = vec4(c.rgb, 1.0); }\n");
        // CRT ringan: garis pindai per baris game + kisi warna tipis. u_size = ukuran baris logis.
        m_fx[1] = buildFx(vs,
            "void main() { vec4 c = texture2D(u_tex, v_uv); if (u_swap > 0.5) c = c.bgra;\n"
            "  float d = fract(v_uv.y * u_size.y) * 2.0 - 1.0; float line = 1.0 - 0.35 * d * d;\n"
            "  float x = mod(floor(gl_FragCoord.x), 3.0);\n"
            "  vec3 mask = x < 0.5 ? vec3(1.0, 0.85, 0.85) : (x < 1.5 ? vec3(0.85, 1.0, 0.85) : vec3(0.85, 0.85, 1.0));\n"
            "  gl_FragColor = vec4(c.rgb * mask * line * 1.18, 1.0); }\n");
        glGenTextures(1, &m_texV); glGenTextures(1, &m_texU); glGenTextures(1, &m_texM);
        {   // mask scanline awal 1x1 putih (unit tekstur 1), supaya tidak pernah "tidak lengkap"
            const GLubyte w1[4] = { 255, 255, 255, 255 };
            glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, m_texM);
            glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, w1);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glActiveTexture(GL_TEXTURE0);
        }
        glDisable(GL_DEPTH_TEST);
        const char* gv = (const char*)glGetString(GL_VENDOR); const char* gr = (const char*)glGetString(GL_RENDERER);
        npsx_log("GL raw: shader ok=%d vendor=%s renderer=%s", (int)ok, gv ? gv : "(null)", gr ? gr : "(null)");
        m_ok = ok && gv != 0 && m_uTex >= 0 && m_uSwap >= 0 && m_uOpq >= 0;   // GL tidak berfungsi -> jangan tinggalkan layar hitam
    }
    void resizeGL(int w, int h) { glViewport(0, 0, w, h); }
    // unggah gambar ke tekstur (alokasi ulang hanya bila ukuran/format berubah) + atur filter
    void upload(GLuint tex, int w, int h, GLenum fmt, GLenum type, const void* data, int& cw, int& ch, int& cf, bool linear, int& cl) {
        glBindTexture(GL_TEXTURE_2D, tex);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        const bool realloc = (cw != w || ch != h || cf != (int)type);
        if (realloc) {
            glTexImage2D(GL_TEXTURE_2D, 0, fmt, w, h, 0, fmt, type, data);
            cw = w; ch = h; cf = (int)type;
        } else {
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, fmt, type, data);
        }
        if (realloc || cl != (linear ? 1 : 0)) {   // parameter tekstur hanya diatur ulang bila perlu
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, linear ? GL_LINEAR : GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, linear ? GL_LINEAR : GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            cl = linear ? 1 : 0;
        }
    }
    void quad(const QRect& r, const QRectF& uv = QRectF(0.0, 0.0, 1.0, 1.0)) {
        const float W = (float)width(), H = (float)height();
        const float x0 = r.left() * 2.0f / W - 1.0f, x1 = (r.right() + 1) * 2.0f / W - 1.0f;
        const float y0 = 1.0f - r.top() * 2.0f / H, y1 = 1.0f - (r.bottom() + 1) * 2.0f / H;
        const float u0 = (float)uv.left(), u1 = (float)uv.right(), v0 = (float)uv.top(), v1 = (float)uv.bottom();
        const GLfloat vtx[16] = { x0, y0, u0, v0,   x1, y0, u1, v0,   x0, y1, u0, v1,   x1, y1, u1, v1 };
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 16, vtx);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 16, vtx + 2);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }
    // Mask scanline: 1 x H (H = tinggi video di layar). Tiap baris layar diberi kecerahan menurut posisinya di dalam baris sumber
    // (atas terang, bawah gelap) sehingga garis tetap sejajar dengan baris game pada skala berapa pun.
    void updateMask(int H, int srcH, int lvl) {
        static const double ST[5] = { 0.25, 0.40, 0.55, 0.70, 0.85 };   // kegelapan garis per level 1..5
        if (lvl < 1) lvl = 1; if (lvl > 5) lvl = 5;
        if (H < 1) H = 1; if (H > 2048) H = 2048; if (srcH < 1) srcH = 1;
        if (H == m_maskH && srcH == m_maskSrc && lvl == m_maskLvl) return;
        QVector<quint32> buf(H);
        for (int y = 0; y < H; ++y) {
            const double t = (y + 0.5) * srcH / H, fr = t - (int)t;
            int v = (int)(255.0 * (1.0 - ST[lvl - 1] * fr * fr) + 0.5); if (v < 0) v = 0; if (v > 255) v = 255;
            buf[y] = 0xff000000u | (v << 16) | (v << 8) | v;
        }
        glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, m_texM);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, H, 0, GL_RGBA, GL_UNSIGNED_BYTE, buf.constData());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glActiveTexture(GL_TEXTURE0);
        m_maskH = H; m_maskSrc = srcH; m_maskLvl = lvl;
    }
    void paintGL() {
#ifndef NPSX_EGL
        if (QGLContext::currentContext() != context()) makeCurrent();   // jaga-jaga: konteks harus aktif sebelum gl*
#endif
        if (!m_ok) {   // OpenGL ES 2.0 langsung tidak berfungsi di perangkat ini: kembali ke mode CPU (layar + tombol sentuh tampil lagi)
            if (!m_failSent) {
                m_failSent = true;
                npsx_log("GL raw: tidak berfungsi, kembali ke mode CPU");
                QMetaObject::invokeMethod(m_emu, "glFailed", Qt::QueuedConnection);
            }
            return;
        }
        const bool lg = (m_n < 3); ++m_n; const bool dg = lg || (m_n == 120);
        if (lg) npsx_log("GL raw #%d: mulai %dx%d", m_n, width(), height());
        glViewport(0, 0, width(), height());
        glDisable(GL_BLEND);
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        glUseProgram(m_prog);
        glUniform1i(m_uTex, 0);
        if (m_uMask >= 0) glUniform1i(m_uMask, 1);
        if (m_uScan >= 0) glUniform1f(m_uScan, 0.0f);
        glActiveTexture(GL_TEXTURE0);
        glEnableVertexAttribArray(0); glEnableVertexAttribArray(1);
        if (lg) npsx_log("GL raw #%d: siap", m_n);

        const QImage& f = Core::get().frame();
        if (!f.isNull()) {
            QRect r = m_emu->targetRect(f);
            bool smooth = false;
            const QImage* img = m_emu->filtered(f, r.size(), smooth);
            QImage conv;
            const QImage::Format fm = img->format();
            // RGB565 langsung ke GPU = tanpa konversi piksel di CPU (jauh lebih ringan di ARM11). Diverifikasi otomatis di bawah.
            if (g_gl565) {
                if ((fm != QImage::Format_RGB16 && fm != QImage::Format_RGB32) || (fm == QImage::Format_RGB16 && (img->width() & 1))) {
                    conv = img->convertToFormat(QImage::Format_RGB32); img = &conv;
                }
            } else if (fm != QImage::Format_RGB32) { conv = img->convertToFormat(QImage::Format_RGB32); img = &conv; }
            if (dg) npsx_log("GL raw #%d: isi frame core=0x%06x, dikirim=0x%06x, target %d,%d %dx%d", m_n,
                             (unsigned)npsxSample(f), (unsigned)npsxSample(*img), r.left(), r.top(), r.width(), r.height());
            const bool rgb16 = (img->format() == QImage::Format_RGB16);
            if (lg) npsx_log("GL raw #%d: video %dx%d %s", m_n, img->width(), img->height(), rgb16 ? "RGB565" : "RGBA8888");
            upload(m_texV, img->width(), img->height(), rgb16 ? GL_RGB : GL_RGBA,
                   rgb16 ? GL_UNSIGNED_SHORT_5_6_5 : GL_UNSIGNED_BYTE, img->constBits(), m_vw, m_vh, m_vfmt,
                   smooth || m_emu->m_glFilter == 0 || m_emu->m_glFilter >= 3, m_linV);
            if (lg) npsx_log("GL raw #%d: video terunggah", m_n);
            glUniform1f(m_uSwap, rgb16 ? 0.0f : 1.0f);
            glUniform1f(m_uOpq, 1.0f);
            const bool scan = (m_emu->m_glFilter == 2 && m_uScan >= 0 && m_uMask >= 0);
            if (scan) updateMask(r.height(), img->height(), m_emu->m_glScanLvl);
            if (m_uScan >= 0) glUniform1f(m_uScan, scan ? 1.0f : 0.0f);
            const GLuint fx = (m_emu->m_glFilter == 3) ? m_fx[0] : (m_emu->m_glFilter == 4) ? m_fx[1] : 0;
            if (fx) {
                const int w = img->width(), h = img->height();
                const int lines = (m_emu->m_glFilter == 4 && h > 300) ? h / 2 : h;
                glUseProgram(fx);
                glUniform1i(glGetUniformLocation(fx, "u_tex"), 0);
                glUniform1f(glGetUniformLocation(fx, "u_swap"), rgb16 ? 0.0f : 1.0f);
                glUniform2f(glGetUniformLocation(fx, "u_size"), (float)w, (float)lines);
                glUniform2f(glGetUniformLocation(fx, "u_scale"), qMax(1.0f, (float)r.width() / w), qMax(1.0f, (float)r.height() / h));
                quad(r);
                glUseProgram(m_prog);                        // lapisan tombol/menu tetap pakai shader biasa
            } else {
                quad(r);
            }
            if (m_uScan >= 0) glUniform1f(m_uScan, 0.0f);
            if (rgb16 && g_gl565 && !g_gl565ok && m_n >= 2 && m_n <= 90 && npsxSample(*img) != 0) {
                // verifikasi: sumber tidak hitam, tapi apakah hasil gambar GPU juga tidak hitam?
                quint32 acc = 0; GLubyte row[4 * 640];
                for (int j = 1; j <= 5; ++j) {
                    const int y = height() - 1 - (r.top() + r.height() * j / 6);
                    const int w = r.width() < 640 ? r.width() : 640;
                    glReadPixels(r.left(), y, w, 1, GL_RGBA, GL_UNSIGNED_BYTE, row);
                    for (int i = 0; i < w * 4; i += 4) acc |= row[i] | row[i + 1] | row[i + 2];
                }
                if (acc) { g_gl565ok = true; npsx_log("GL: video RGB565 langsung terverifikasi (frame #%d)", m_n); }
                else { g_gl565 = false; m_vw = m_vh = m_vfmt = 0; npsx_log("GL: video RGB565 tampil hitam, kembali ke RGBA8888 (frame #%d)", m_n); }
            }
            if (dg) {   // baca balik satu piksel di tengah video: hitam di sini = masalah tekstur/GPU, bukan UI
                GLubyte px[4] = { 0, 0, 0, 0 };
                glReadPixels(r.left() + r.width() / 2, height() - 1 - (r.top() + r.height() / 2), 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
                npsx_log("GL raw #%d: video tergambar, piksel tengah=%02x%02x%02x%02x", m_n, px[0], px[1], px[2], px[3]);
            }
        }

        // Lapisan UI (tombol layar, FPS, menu): digambar di gambar raster hanya bila berubah, lalu jadi satu tekstur
        const QSize sz = size();
        const bool always = m_emu->m_menuOpen || m_emu->m_editing || m_emu->m_showLog;
        const quint32 sig = m_emu->uiSig();
        if (always || sig != m_sig || m_ov.size() != sz) {
            if (m_ov.size() != sz) m_ov = QImage(sz, QImage::Format_ARGB32_Premultiplied);   // buffer dipakai ulang, tidak dialokasi tiap perubahan
            m_ov.fill(0);
            m_emu->m_uiLayer = !always;
            { QPainter q(&m_ov); m_emu->paintUi(q); }
            m_emu->m_uiLayer = false;
            if (lg) npsx_log("GL raw #%d: UI digambar", m_n);
            // cari kotak piksel yang terisi: hanya bagian itu yang diunggah & digambar (bukan 640x480 penuh tiap frame)
            const int W = sz.width(), H = sz.height();
            int bx0 = W, bx1 = -1, by0 = H, by1 = -1;
            for (int y = 0; y < H; ++y) {
                const quint32* l = (const quint32*)m_ov.constScanLine(y);
                int x = 0; while (x < W && !l[x]) ++x;
                if (x >= W) continue;
                int e = W - 1; while (e > x && !l[e]) --e;
                if (x < bx0) bx0 = x; if (e > bx1) bx1 = e;
                if (y < by0) by0 = y; by1 = y;
            }
            const QRect nb = (bx1 >= 0) ? QRect(bx0, by0, bx1 - bx0 + 1, by1 - by0 + 1) : QRect();
            if (m_uw != W || m_uh != H) {
                upload(m_texU, W, H, GL_RGBA, GL_UNSIGNED_BYTE, m_ov.constBits(), m_uw, m_uh, m_vfmtU(), false, m_linU);
            } else {
                int r0 = m_ovY0, r1 = m_ovY1;                     // baris lama (harus terhapus) + baris baru
                if (bx1 >= 0) { if (r1 < r0) { r0 = by0; r1 = by1; } else { if (by0 < r0) r0 = by0; if (by1 > r1) r1 = by1; } }
                if (r1 >= r0) {
                    glBindTexture(GL_TEXTURE_2D, m_texU);
                    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
                    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, r0, W, r1 - r0 + 1, GL_RGBA, GL_UNSIGNED_BYTE, m_ov.constScanLine(r0));
                }
            }
            m_ovBox = nb; m_ovY0 = (bx1 >= 0) ? by0 : 0; m_ovY1 = (bx1 >= 0) ? by1 : -1;
            m_sig = always ? ~sig : sig;      // setelah menu/edit ditutup, lapisan pasti dibuat ulang
            if (lg) npsx_log("GL raw #%d: UI terunggah kotak %d,%d %dx%d", m_n, nb.left(), nb.top(), nb.width(), nb.height());
        }
        if (!m_ovBox.isNull()) {                                  // UI kosong (mis. tombol disembunyikan) = lewati satu lapisan blend layar penuh
            glBindTexture(GL_TEXTURE_2D, m_texU);
            glEnable(GL_BLEND);
            glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
            glUniform1f(m_uSwap, 1.0f);
            glUniform1f(m_uOpq, 0.0f);
            quad(m_ovBox, QRectF((double)m_ovBox.left() / sz.width(), (double)m_ovBox.top() / sz.height(),
                                 (double)m_ovBox.width() / sz.width(), (double)m_ovBox.height() / sz.height()));
        }
        if (!always) drawSprites();
        if (dg) {
            GLubyte px[4] = { 0, 0, 0, 0 };
            glReadPixels(width() / 2, height() / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
            npsx_log("GL raw #%d: setelah UI, piksel tengah=%02x%02x%02x%02x", m_n, px[0], px[1], px[2], px[3]);
        }
        glDisable(GL_BLEND);
        if (lg) npsx_log("GL raw #%d: selesai, glGetError=0x%x", m_n, (unsigned)glGetError());
        if (m_n == 1) QTimer::singleShot(800, m_emu, SLOT(glGuardOff()));   // gambar pertama aman -> lepas penanda crash
    }
    int& m_vfmtU() { return m_ufmt; }
    // Tombol ditekan & kenop analog: tiap gambar diunggah sekali, lalu hanya digambar di posisinya.
    void drawSprites() {
        QList<QPair<QPixmap, QPoint> > list;
        m_emu->dynSprites(list);
        if (list.isEmpty()) return;
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glUniform1f(m_uSwap, 1.0f);
        glUniform1f(m_uOpq, 0.0f);
        for (int i = 0; i < list.size(); ++i) {
            const QPixmap& pm = list[i].first;
            if (pm.isNull()) continue;
            GLuint t = m_spr.value(pm.cacheKey(), 0);
            if (!t) {
                if (m_spr.size() > 48) {                     // gambar lama (tata letak sudah berubah): buang
                    foreach (GLuint old, m_spr) glDeleteTextures(1, &old);
                    m_spr.clear();
                }
                const QImage im = pm.toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);
                glGenTextures(1, &t);
                glBindTexture(GL_TEXTURE_2D, t);
                glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, im.width(), im.height(), 0, GL_RGBA, GL_UNSIGNED_BYTE, im.constBits());
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                m_spr.insert(pm.cacheKey(), t);
            }
            glBindTexture(GL_TEXTURE_2D, t);
            quad(QRect(list[i].second, pm.size()));
        }
    }
#else
    void paintEvent(QPaintEvent*) { m_emu->glPaint(this); }
#endif
private:
    EmuWidget* m_emu;
#ifdef NPSX_EGL
    EGLDisplay m_dpy; EGLSurface m_surf; EGLContext m_ctx; EGLConfig m_cfg; int m_sw, m_sh; bool m_glInit, m_bound, m_bindFailed; int m_swaps, m_rebuilds, m_good, m_okSwaps; bool m_retry, m_shared, m_down, m_rebuildSent;
#endif
#ifdef NPSX_GLRAW
    GLuint m_fx[2];
    GLuint m_prog, m_texV, m_texU, m_texM; GLint m_uTex, m_uSwap, m_uOpq, m_uScan, m_uMask; bool m_ok, m_failSent;
    int m_maskH, m_maskSrc, m_maskLvl, m_vs;   // tekstur mask scanline (1 x tinggi layar), vsync yang sedang berlaku
    int m_vw, m_vh, m_vfmt, m_uw, m_uh, m_ufmt; quint32 m_sig; int m_n; QImage m_ov;
    QMap<qint64, GLuint> m_spr;
    int m_linV, m_linU, m_ovY0, m_ovY1; QRect m_ovBox;   // cache filter tekstur; kotak & baris UI yang terisi
#endif
};

// Matikan permukaan GL dengan urutan yang benar: bongkar EGL SEKARANG (sinkron), sembunyikan, baru hapus objek Qt-nya
// (deleteLater: aman walau dipanggil dari event permukaan itu sendiri).
static void npsxKillGl(GlSurface*& g, bool dropCtx) {
    if (!g) return;
#ifdef NPSX_EGL
    g->shutdown(dropCtx);
#else
    Q_UNUSED(dropCtx);
#endif
    g->hide(); g->deleteLater(); g = 0;
}
#endif

// id item menu
enum {
    MI_RESUME = 0, MI_SAVE, MI_LOAD, MI_SLOT, MI_VIDEO, MI_AUDIO, MI_CONTROLS, MI_EXIT,  // halaman 0: Menu
    MI_VIEW, MI_CLOCK, MI_DRC, MI_ASKIP, MI_SKIP, MI_FASTGPU, MI_FPS, MI_BOOT, MI_LIGHT, MI_BLEND, MI_FILTER, MI_BACK, // halaman 1: Video
    MI_VOL, MI_VOLP, MI_STRETCH,                                                                        // halaman 2: Audio
    MI_KEYS, MI_PADMENU,                                                                  // halaman 3: Atur tombol
    MI_KEYRESET,                                                                          // halaman 4: Atur tombol fisik
    MI_PADON, MI_PADSIZE, MI_PADOP, MI_MACRO1, MI_MACRO2, MI_PADEDIT, MI_PADRESET,                              // halaman 5: Atur tombol layar
    MI_CPU = 90, MI_NOBLEND, MI_SINTERP, MI_LOG, MI_GLF, MI_VSYNC, MI_SCANLVL, MI_FPSLOCK, MI_DITHER, MI_DEINT,
    MI_SCREEN = 120, MI_ASPECT, MI_INTSCALE, MI_CDTURBO, MI_ANALOG, MI_SWAP,                                                  // menu & halaman 6: CPU
    MI_KEY0 = 100                                                                         // 100..113 = aksi tombol
};

// jenis & simbol tombol layar
enum { K_DPAD = 0, K_FACE, K_SHOULDER, K_SYS, K_MACRO };
enum { SYM_TRI = 0, SYM_CIRCLE, SYM_CROSS, SYM_SQUARE };

static const qreal PADOP[4] = { 0.25, 0.40, 0.55, 0.75 };
static const char* GROUPNAME[G_COUNT] = { "D-Pad", "Aksi", "L1", "R1", "Select", "MENU", "PAD", "L2", "Start", "R2", "M1", "M2", "Analog Kiri", "Analog Kanan", "Beralih" };
// Pilihan fungsi tombol makro (urutan = urutan siklus di menu)
static const int NMACRO = 15;
static const int MACRO_FN[NMACRO] = { -1,
    RETRO_DEVICE_ID_JOYPAD_A, RETRO_DEVICE_ID_JOYPAD_X, RETRO_DEVICE_ID_JOYPAD_B, RETRO_DEVICE_ID_JOYPAD_Y,
    RETRO_DEVICE_ID_JOYPAD_L, RETRO_DEVICE_ID_JOYPAD_L2, RETRO_DEVICE_ID_JOYPAD_R, RETRO_DEVICE_ID_JOYPAD_R2,
    RETRO_DEVICE_ID_JOYPAD_START, RETRO_DEVICE_ID_JOYPAD_SELECT,
    RETRO_DEVICE_ID_JOYPAD_UP, RETRO_DEVICE_ID_JOYPAD_DOWN, RETRO_DEVICE_ID_JOYPAD_LEFT, RETRO_DEVICE_ID_JOYPAD_RIGHT };
static const char* MACRO_NAME[NMACRO] = { "Mati", "Bulat", "Segitiga", "X", "Kotak", "L1", "L2", "R1", "R2",
    "Start", "Select", "Atas", "Bawah", "Kiri", "Kanan" };
static const char* MACRO_SHORT[NMACRO] = { "", "", "", "", "", "L1", "L2", "R1", "R2", "STA", "SEL", "UP", "DN", "LF", "RT" };
static int macroIndex(int fn) { for (int i = 0; i < NMACRO; ++i) if (MACRO_FN[i] == fn) return i; return -1; }

static const int NCPUCLK = 21;
static const int CPUCLKS[NCPUCLK] = { 1, 5, 10, 15, 20, 25, 30, 35, 40, 45, 50, 57, 58, 64, 70, 78, 88, 100, 117, 140, 175 };

static int stepCpuClock(int cur, int dir) {
    int idx = 0, bestDiff = 9999;
    for (int i = 0; i < NCPUCLK; ++i) {
        int d = cur - CPUCLKS[i];
        if (d < 0) d = -d;
        if (d < bestDiff) { bestDiff = d; idx = i; }
    }
    return CPUCLKS[(idx + dir + NCPUCLK) % NCPUCLK];
}

// Aksi yang bisa di-mapping ke tombol fisik
struct Act { const char* name; unsigned id; };
static const int NACT = 14;
static const Act ACTS[NACT] = {
    { "Atas",     RETRO_DEVICE_ID_JOYPAD_UP },
    { "Bawah",    RETRO_DEVICE_ID_JOYPAD_DOWN },
    { "Kiri",     RETRO_DEVICE_ID_JOYPAD_LEFT },
    { "Kanan",    RETRO_DEVICE_ID_JOYPAD_RIGHT },
    { "X Silang", RETRO_DEVICE_ID_JOYPAD_B },
    { "O Bulat",  RETRO_DEVICE_ID_JOYPAD_A },
    { "Kotak",    RETRO_DEVICE_ID_JOYPAD_Y },
    { "Segitiga", RETRO_DEVICE_ID_JOYPAD_X },
    { "L1",       RETRO_DEVICE_ID_JOYPAD_L },
    { "L2",       RETRO_DEVICE_ID_JOYPAD_L2 },
    { "R1",       RETRO_DEVICE_ID_JOYPAD_R },
    { "R2",       RETRO_DEVICE_ID_JOYPAD_R2 },
    { "Select",   RETRO_DEVICE_ID_JOYPAD_SELECT },
    { "Start",    RETRO_DEVICE_ID_JOYPAD_START }
};

// Tombol bawaan (Nokia E6 QWERTY + D-pad)
struct DefKey { int key; unsigned id; };
static const DefKey DEFKEYS[] = {
    { Qt::Key_Up, RETRO_DEVICE_ID_JOYPAD_UP }, { Qt::Key_Down, RETRO_DEVICE_ID_JOYPAD_DOWN },
    { Qt::Key_Left, RETRO_DEVICE_ID_JOYPAD_LEFT }, { Qt::Key_Right, RETRO_DEVICE_ID_JOYPAD_RIGHT },
    { Qt::Key_Return, RETRO_DEVICE_ID_JOYPAD_B }, { Qt::Key_Enter, RETRO_DEVICE_ID_JOYPAD_B },
    { Qt::Key_Select, RETRO_DEVICE_ID_JOYPAD_B }, { Qt::Key_L, RETRO_DEVICE_ID_JOYPAD_B },
    { Qt::Key_Z, RETRO_DEVICE_ID_JOYPAD_B },
    { Qt::Key_P, RETRO_DEVICE_ID_JOYPAD_A }, { Qt::Key_X, RETRO_DEVICE_ID_JOYPAD_A },
    { Qt::Key_K, RETRO_DEVICE_ID_JOYPAD_Y }, { Qt::Key_A, RETRO_DEVICE_ID_JOYPAD_Y },
    { Qt::Key_O, RETRO_DEVICE_ID_JOYPAD_X }, { Qt::Key_S, RETRO_DEVICE_ID_JOYPAD_X },
    { Qt::Key_U, RETRO_DEVICE_ID_JOYPAD_L }, { Qt::Key_Q, RETRO_DEVICE_ID_JOYPAD_L },
    { Qt::Key_J, RETRO_DEVICE_ID_JOYPAD_L2 }, { Qt::Key_1, RETRO_DEVICE_ID_JOYPAD_L2 },
    { Qt::Key_I, RETRO_DEVICE_ID_JOYPAD_R }, { Qt::Key_W, RETRO_DEVICE_ID_JOYPAD_R },
    { Qt::Key_M, RETRO_DEVICE_ID_JOYPAD_R2 }, { Qt::Key_2, RETRO_DEVICE_ID_JOYPAD_R2 },
    { Qt::Key_Space, RETRO_DEVICE_ID_JOYPAD_START },
    { Qt::Key_Shift, RETRO_DEVICE_ID_JOYPAD_SELECT }, { Qt::Key_Control, RETRO_DEVICE_ID_JOYPAD_SELECT },
    { Qt::Key_N, RETRO_DEVICE_ID_JOYPAD_SELECT }
};
static const int NDEFKEYS = sizeof(DEFKEYS) / sizeof(DEFKEYS[0]);

static QString keyName(int k) {
    switch (k) {
    case Qt::Key_Up: return "Atas";   case Qt::Key_Down: return "Bawah";
    case Qt::Key_Left: return "Kiri"; case Qt::Key_Right: return "Kanan";
    case Qt::Key_Return: case Qt::Key_Enter: return "Enter";
    case Qt::Key_Select: return "Tengah"; case Qt::Key_Space: return "Spasi";
    case Qt::Key_Shift: return "Shift"; case Qt::Key_Control: return "Ctrl";
    case Qt::Key_Tab: return "Tab";
    }
    QString s = QKeySequence(k).toString();
    if (s.isEmpty()) s = "#" + QString::number(k, 16);
    return s;
}

EmuWidget* EmuWidget::s_inst = 0;

// Catat kejadian sentuh ke npsx.log hanya bila "bentuknya" berubah (jumlah jari/status), maks 400 baris.
static void logTouch(QEvent::Type t, const QTouchEvent* te) {
    static QString last; static int lines = 0;
    if (lines >= 20) return;
    QString sig = t == QEvent::TouchBegin ? "Begin" : t == QEvent::TouchEnd ? "End" : "Update";
    sig += QString(" n=%1").arg(te->touchPoints().size());
    foreach (const QTouchEvent::TouchPoint& tp, te->touchPoints()) {
        char st = tp.state() == Qt::TouchPointPressed ? 'P' : tp.state() == Qt::TouchPointMoved ? 'M'
                : tp.state() == Qt::TouchPointStationary ? 'S' : 'R';
        sig += QString(" [id%1 %2]").arg(tp.id()).arg(st);
    }
    if (sig == last) return;
    last = sig; ++lines;
    npsx_log("TOUCH %s", sig.toLatin1().constData());
}

static QFont pxFont(int px, bool bold) {
    QFont f("Nokia Sans S60");
    f.setPixelSize(px);
    f.setBold(bold);
    return f;
}

// Langkah volume: 0..10 per 1%, lalu 15..400 per 5%
static int stepVol(int v, int dir) {
    if (dir > 0) v = v < 10 ? v + 1 : (v / 5 + 1) * 5;
    else         v = v <= 10 ? v - 1 : ((v + 4) / 5 - 1) * 5;
    return qBound(0, v, 400);
}

EmuWidget::EmuWidget(QWidget* p) : QWidget(p), m_next(0), m_showPad(true), m_padMode(0), m_menuOpen(false),
    m_touchSeen(false), m_sel(0), m_page(0), m_waitAct(-1), m_light(true), m_blend(false), m_fastGpu(true), m_showFps(false),
    m_bootlogo(true), m_stretch(true), m_skip(0), m_autoSkip(true), m_noBlend(true), m_simpleSnd(false), m_slot(1), m_view(0), m_vol(50), m_filter(0), m_fimgFc(0), m_fimgEff(-1), m_padSize(1), m_padOpIdx(1), m_analog(0),
    m_editing(false), m_dragGrp(-1), m_lastFc(0), m_navKey(0) {
    m_fpsRun = m_fpsDraw = 0; m_fpsT = 0;
    m_keyMask = 0; m_touchMask = 0; m_showLog = false; m_logMode = 0;
    m_gpu = false; m_glBilinear = true; m_glFilter = 0; m_glScanLvl = 3; m_fpsLock = 0; m_dither = 0; m_deint = 0; m_aspect = 0; m_intScale = false; m_cdTurbo = false; m_nextDraw = 0.0; m_vsync = false; m_gpuGuard = false; m_gl = 0; m_glRebuilds = 0;
    m_macroFn[0] = RETRO_DEVICE_ID_JOYPAD_A; m_macroFn[1] = -1;
    m_macroOn[0] = m_macroOn[1] = m_macroHeld[0] = m_macroHeld[1] = false;
    m_nativeSeen = false; m_nativeLog = 0; s_inst = this;
    m_dbgPts = 0; m_dbgMaxPts = 0; m_dbgTouchEv = 0; m_dbgMouseEv = 0;
    setAttribute(Qt::WA_AcceptTouchEvents);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setFocusPolicy(Qt::StrongFocus);
    connect(&m_t, SIGNAL(timeout()), SLOT(frame()));
    connect(&m_navT, SIGNAL(timeout()), SLOT(navTick()));
    m_stickHeld[0] = m_stickHeld[1] = false;
    m_stickMode = m_swapHeld = m_uiLayer = false; m_swapMode = 0;
    loadSettings();
    loadKeys();
}

void EmuWidget::loadSettings() {
    QSettings s("NRetro", "NPSX");
    m_light    = s.value("light", true).toBool();      // pencahayaan: wajib ON agar warna rumput benar
    m_blend    = s.value("blend", false).toBool();
    m_showFps  = s.value("showfps", false).toBool();
    m_logMode  = s.value("logmode", s.value("showlog", false).toBool() ? 1 : 0).toInt();   // 0 ON, 1 ON + Tampilkan, 2 OFF
    if (m_logMode < 0 || m_logMode > 2) m_logMode = 0;
    m_showLog  = (m_logMode == 1);
    npsx_log_enable(m_logMode != 2);
    {   // Filter GPU OpenGL ES: 0 Bilinear, 1 Nearest, 2 Scanlines, 3 Sharp Bilinear, 4 CRT (pengaturan lama "glfilter": true=Bilinear, false=None=Nearest)
        int gf = s.value("glfilter2", -1).toInt();
        if (gf < 0 || gf > 4) gf = s.value("glfilter", true).toBool() ? 0 : 1;
        m_glFilter = gf; m_glBilinear = (gf == 0);
        m_vsync = s.value("vsync", false).toBool();
        m_glScanLvl = s.value("scanlvl", 3).toInt(); if (m_glScanLvl < 1 || m_glScanLvl > 5) m_glScanLvl = 3;
        m_fpsLock = s.value("fpslock", 0).toInt(); if (m_fpsLock != 0 && (m_fpsLock < 10 || m_fpsLock > 60 || m_fpsLock % 5)) m_fpsLock = 0;
    }
    m_dither = s.value("dither", 0).toInt(); if (m_dither < 0 || m_dither > 1) m_dither = 0;
    m_deint  = s.value("deint", 0).toInt();  if (m_deint < 0 || m_deint > 3) m_deint = 0;
    m_aspect = s.value("aspect", 0).toInt(); if (m_aspect < 0 || m_aspect > 2) m_aspect = 0;
    m_intScale = s.value("intscale", false).toBool();
    m_cdTurbo = s.value("cdturbo", false).toBool();
    m_fastGpu  = s.value("fastgpu", true).toBool();      // renderer GPU Unai cepat aktif secara default
    m_bootlogo = s.value("bootlogo", true).toBool();
    m_stretch  = s.value("tstretch", true).toBool();     // Time-stretch audio (nada tetap saat emulasi melambat)
    const int oldSkip = s.value("skip", 0).toInt();       // lama: 0=Auto, 1=Mati, 2..4 = 1..3
    m_autoSkip = s.value("askip", oldSkip == 0).toBool();
    m_noBlend  = s.value("noblend3", true).toBool();
    m_simpleSnd = s.value("ssimple", false).toBool();
    m_skip     = s.value("skip2", oldSkip > 0 ? oldSkip - 1 : 0).toInt();   // 0=Mati, 1..3
    m_padMode = s.value("padmode", s.value("pad", true).toBool() ? 0 : 1).toInt();   // 0 ON, 1 ON + Sembunyikan, 2 OFF
    if (m_padMode < 0 || m_padMode > 2) m_padMode = 0;
    m_showPad  = (m_padMode == 0);
    m_slot     = s.value("slot", 1).toInt();
    const int oldView = s.value("view", 0).toInt();        // format lama: 2 = 1:1 (32-bit)
    const int v2 = s.value("view2", oldView == 2 ? 3 : oldView).toInt();   // 0,1,2,3 tanpa Native
    m_view     = s.value("view3", v2 == 0 ? 0 : v2 + 1).toInt();           // 0,1(Native),2,3,4
    m_vol      = s.value("vol2", 50).toInt();
    if (s.contains("filter2")) {
        m_filter = s.value("filter2", 0).toInt();
    } else {                                            // pengaturan versi lama: urutan filter sudah berubah
        static const int OLD[] = { FLT_NONE, FLT_NEAREST, FLT_SCALE2X, FLT_SCALE3X, FLT_HQ2X, FLT_HQ4X,
            FLT_XBRZ2X, FLT_XBRZ3X, FLT_SAI2X, FLT_FXAA, FLT_SCANLINES, FLT_GRAY, FLT_VIVID };
        int old = s.value("filter", 0).toInt();
        m_filter = (old >= 0 && old < 13) ? OLD[old] : FLT_NONE;
    }
    m_padSize  = s.value("psz", 1).toInt();
    m_padOpIdx = s.value("pop", 1).toInt();
    m_swapMode = s.value("dpadanalog", s.value("swapbtn", false).toBool() ? 2 : 0).toInt();   // 0 OFF, 1 ON, 2 ON + Tombol
    if (m_swapMode < 0 || m_swapMode > 2) m_swapMode = 0;
    if (m_swapMode != 2) m_stickMode = (m_swapMode == 1);
    m_analog = s.value("analog", 0).toInt(); if (m_analog < 0 || m_analog > 3) m_analog = 0;
    int clk    = s.value("cpuclk", 50).toInt();
    for (int g = 0; g < G_COUNT; ++g)
        m_off[g] = QPoint(s.value("off/" + QString::number(g) + "x", 0).toInt(),
                          s.value("off/" + QString::number(g) + "y", 0).toInt());
    if (!s.contains("off/" + QString::number(G_L2) + "x"))    m_off[G_L2]    = m_off[G_L1];
    if (!s.contains("off/" + QString::number(G_R2) + "x"))    m_off[G_R2]    = m_off[G_R1];
    if (!s.contains("off/" + QString::number(G_START) + "x")) m_off[G_START] = m_off[G_SELECT];
    m_macroFn[0] = s.value("mfn0", (int)RETRO_DEVICE_ID_JOYPAD_A).toInt();
    m_macroFn[1] = s.value("mfn1", -1).toInt();
    for (int i = 0; i < 2; ++i) { if (macroIndex(m_macroFn[i]) < 0) m_macroFn[i] = (i == 0 ? (int)RETRO_DEVICE_ID_JOYPAD_A : -1); m_macroOn[i] = false; }
    if (m_skip < 0 || m_skip > 4) m_skip = 0;
    if (m_autoSkip && m_skip == 0) m_skip = 1;
    if (m_slot < 1 || m_slot > 5) m_slot = 1;
    if (m_view == 4) m_view = 3;                       // Native (32-bit) sudah dihapus -> Native (CPU 16-bit)
    if (m_view < 0 || m_view > 5 || m_view == 1 || m_view == 2) m_view = 0;   // 1 & 2 sudah dihapus (isinya sama dengan 0)
    if (s.value("gpuguard", false).toBool()) {           // sesi sebelumnya berhenti saat OpenGL ES dinyalakan: kembali ke mode CPU
        if (m_view == 5) m_view = 0;
        m_gpuErr = "crash terdeteksi";
        s.setValue("view3", m_view); s.remove("gpuguard"); s.sync();
    }
    if (m_filter < 0 || m_filter >= FLT_COUNT) m_filter = 0;
    if (m_vol < 0) m_vol = 0;
    if (m_vol > 400) m_vol = 400;
    if (m_padSize < 0 || m_padSize > 2) m_padSize = 1;
    if (m_padOpIdx < 0 || m_padOpIdx > 3) m_padOpIdx = 1;
    if (clk < 30 || clk > 175) clk = 50;
    Core::get().setCpuClock(clk);
    Core::get().setDynarec(s.value("drc2", false).toBool());
}

void EmuWidget::saveSettings() {
    QSettings s("NRetro", "NPSX");
    s.setValue("light", m_light); s.setValue("blend", m_blend); s.setValue("fastgpu", m_fastGpu); s.setValue("showfps", m_showFps); s.setValue("logmode", m_logMode); s.setValue("glfilter", m_glBilinear); s.setValue("glfilter2", m_glFilter); s.setValue("vsync", m_vsync); s.setValue("scanlvl", m_glScanLvl); s.setValue("fpslock", m_fpsLock);
    s.setValue("dither", m_dither); s.setValue("deint", m_deint);
    s.setValue("aspect", m_aspect); s.setValue("intscale", m_intScale); s.setValue("cdturbo", m_cdTurbo);
    s.setValue("bootlogo", m_bootlogo); s.setValue("tstretch", m_stretch); s.setValue("askip", m_autoSkip); s.setValue("skip2", m_skip); s.setValue("noblend3", m_noBlend); s.setValue("ssimple", m_simpleSnd); s.setValue("cpuclk", Core::get().cpuClock()); s.setValue("drc2", Core::get().dynarec());
    s.setValue("padmode", m_padMode); s.setValue("slot", m_slot); s.setValue("view3", m_view);
    s.setValue("mfn0", m_macroFn[0]); s.setValue("mfn1", m_macroFn[1]);
    s.setValue("vol2", m_vol); s.setValue("filter2", m_filter); s.setValue("psz", m_padSize); s.setValue("pop", m_padOpIdx); s.setValue("analog", m_analog); s.setValue("dpadanalog", m_swapMode);
    for (int g = 0; g < G_COUNT; ++g) {
        s.setValue("off/" + QString::number(g) + "x", m_off[g].x());
        s.setValue("off/" + QString::number(g) + "y", m_off[g].y());
    }
    s.sync();
}

void EmuWidget::applySettings() {
    Core& c = Core::get();
    syncGl();                                       // mode OpenGL ES gagal dibuat -> kembali ke mode CPU
    const bool gpu = (m_view == 5) && m_gl != 0;
    c.setVolume(m_vol);
    c.setAnalogPad(m_analog != 0 || (m_swapMode != 0));
    if (m_analog || (m_swapMode != 0)) c.setVar("pcsx_rearmed_analog_combo", "l1+r1+select");   // nyalakan/matikan mode analog di DualShock
    npsx_audio_set_stretch(m_stretch ? 1 : 0);
    c.setCpuClock(c.cpuClock());
    c.setRgb16(m_view <= 1 || m_view == 3 || m_view == 5);   // OpenGL ES: 16-bit murni (RGB565 langsung jadi tekstur)
    c.setNative(m_view >= 3 || gpu);                // GPU: core cukup memberi frame asli (320x240), GPU yang memperbesar
    c.setBilinear(m_view == 2);
    c.setFull32(false);   // jalur 640x480 32-bit buatan sendiri terbukti lebih lambat dari Qt di E6                        // 4:3: hindari konversi ulang oleh Qt
    c.setBoot16(m_noBlend);                         // khusus BIOS: 16-bit walau tampilan 32-bit
    c.setRaw(m_filter != FLT_NONE);                 // filter butuh frame asli (resolusi PSX, RGB32)
    c.setVar("pcsx_rearmed_gpu_unai_lighting", m_light ? "enabled" : "disabled");
    c.setVar("pcsx_rearmed_gpu_unai_blending", m_blend ? "enabled" : "disabled");
    c.setVar("pcsx_rearmed_gpu_unai_old_renderer", m_fastGpu ? "enabled" : "disabled");
    c.setVar("pcsx_rearmed_show_bios_bootlogo", m_bootlogo ? "enabled" : "disabled");
    c.setVar("pcsx_rearmed_spu_interpolation", m_simpleSnd ? "simple" : "gaussian");
    c.setVar("pcsx_rearmed_dithering", m_dither ? "enabled" : "disabled");
    c.setDeint(m_deint);
    c.setVar("pcsx_rearmed_cd_turbo", m_cdTurbo ? "enabled" : "disabled");
    c.setFpsLock(m_fpsLock);
    c.setHalfSkip(m_fpsLock == 0 && m_skip == 4, !m_autoSkip);          // 4 = Frameskip 1.5 (Auto: batas maksimum digilir 1 <-> 2)
    if (m_fpsLock > 0) {
        // Kunci FPS aktif: frameskip diatur oleh Core::updateLock (sekali, bukan per frame)
    } else if (m_skip == 4) {
        // 1.5: core mode "auto" dengan batas 2; Core::runFrame yang menggilir 1 <-> 2
        c.setVar("pcsx_rearmed_frameskip_type", "auto");
        c.setVar("pcsx_rearmed_frameskip_interval", "2");
    } else if (m_autoSkip) {
        c.setVar("pcsx_rearmed_frameskip_type", "auto");
        c.setVar("pcsx_rearmed_frameskip_interval", m_skip == 3 ? "3" : (m_skip == 2 ? "2" : "1"));   // Auto ON: batas maksimum lompat frame
    } else if (m_skip == 0) {
        c.setVar("pcsx_rearmed_frameskip_type", "disabled");
    } else {
        c.setVar("pcsx_rearmed_frameskip_type", "fixed_interval");
        c.setVar("pcsx_rearmed_frameskip_interval", m_skip == 1 ? "1" : (m_skip == 2 ? "2" : "3"));
    }
}

// ---------- mapping tombol fisik ----------
void EmuWidget::defaultKeys() {
    m_keymap.clear();
    for (int i = 0; i < NDEFKEYS; ++i) m_keymap.insert(DEFKEYS[i].key, DEFKEYS[i].id);
}

void EmuWidget::loadKeys() {
    QSettings s("NRetro", "NPSX");
    if (!s.contains("keys/ver")) { defaultKeys(); return; }
    m_keymap.clear();
    for (int i = 0; i < NACT; ++i) {
        QStringList l = s.value("keys/" + QString::number(ACTS[i].id)).toStringList();
        foreach (const QString& t, l) {
            bool ok = false; int k = t.toInt(&ok);
            if (ok && k > 0) m_keymap.insert(k, ACTS[i].id);
        }
    }
}

void EmuWidget::saveKeys() {
    QSettings s("NRetro", "NPSX");
    s.setValue("keys/ver", 1);
    for (int i = 0; i < NACT; ++i) {
        QStringList l;
        for (QMap<int, unsigned>::const_iterator it = m_keymap.constBegin(); it != m_keymap.constEnd(); ++it)
            if (it.value() == ACTS[i].id) l << QString::number(it.key());
        s.setValue("keys/" + QString::number(ACTS[i].id), l);
    }
    s.sync();
}

void EmuWidget::bindKey(int act, int key) {
    unsigned id = ACTS[act].id;
    QList<int> old;
    for (QMap<int, unsigned>::const_iterator it = m_keymap.constBegin(); it != m_keymap.constEnd(); ++it)
        if (it.value() == id) old << it.key();
    foreach (int k, old) m_keymap.remove(k);          // aksi ini hanya memakai tombol baru
    m_keymap.remove(key);                             // lepas dari aksi lain bila sebelumnya dipakai
    m_keymap.insert(key, id);
    saveKeys();
}

QString EmuWidget::keysText(unsigned id) const {
    QStringList names;
    for (QMap<int, unsigned>::const_iterator it = m_keymap.constBegin(); it != m_keymap.constEnd(); ++it)
        if (it.value() == id) names << keyName(it.key());
    return names.isEmpty() ? QString("-") : names.join("/");
}

unsigned EmuWidget::keyToId(int k) const {
    QMap<int, unsigned>::const_iterator it = m_keymap.constFind(k);
    return it == m_keymap.constEnd() ? 99 : it.value();
}

// ---------- jalannya emulasi ----------
bool EmuWidget::start(const QString& path) {
    loadSettings();
    applySettings();
    m_menuOpen = false; m_editing = false; m_touchSeen = false; m_page = 0; m_waitAct = -1;
    m_macroOn[0] = m_macroOn[1] = false;
    bool ok = Core::get().load(path, "E:/PS1/bios", "E:/PS1/saves");   // taruh scph*.bin di E:\PS1\bios
    if (!ok) return false;
    m_clock.start();
    m_next = 0;                                   // dalam mikrodetik
    m_fpsT = 0; m_fpsText.clear(); m_pmFps = QPixmap();
    m_dbgPts = 0; m_dbgMaxPts = 0; m_dbgTouchEv = 0; m_dbgMouseEv = 0;
    m_lastFc = Core::get().frameCount();
    m_t.start(1);
    setFocus();
    // Tombol fisik hanya sampai ke widget yang fokus di jendela aktif (seperti gpSP4Cute).
    window()->activateWindow();
    setFocus(Qt::ActiveWindowFocusReason);
    layoutButtons(); buildPadPixmaps(); layoutMenu();
    return true;
}

void EmuWidget::stop() {
    m_t.stop(); m_navT.stop(); m_navKey = 0;
    m_menuOpen = false; m_editing = false;
    m_macroOn[0] = m_macroOn[1] = false;
    releaseAll();
#ifdef NPSX_GL
    npsxKillGl(m_gl, false);   // lepas memori GPU + permukaan EGL saat kembali ke daftar game
    if (QWidget* g = QWidget::mouseGrabber()) g->releaseMouse();   // jangan ada widget (mis. permukaan GL) yang masih memegang sentuhan
#endif
    Core::get().unload();
}

// Status tombol = tombol fisik ATAU sentuhan, sehingga keduanya bisa dipakai bersamaan
// dan tidak saling menimpa (mis. D-pad fisik + tombol bulat layar).
void EmuWidget::pushButtons() {
    quint32 m = m_keyMask | m_touchMask | macroMask();
    { static quint32 last = 0xffffffffu; static int n = 0;   // diagnosis tombol "nyangkut": catat perubahan status tombol yang dikirim ke core
      if (m != last && n < 30) { ++n; last = m; npsx_log("PAD mask=0x%x (fisik=0x%x sentuh=0x%x)", (unsigned)m, (unsigned)m_keyMask, (unsigned)m_touchMask); } }
    // D-pad sedang jadi analog kiri: tombol fisik mengirim stik DAN D-pad, supaya jalan di mode analog maupun digital.
    int sx = 0, sy = 0;
    if (m_swapMode != 0 && m_stickMode) {
        const quint32 dirs = (1u << RETRO_DEVICE_ID_JOYPAD_UP) | (1u << RETRO_DEVICE_ID_JOYPAD_DOWN) |
                             (1u << RETRO_DEVICE_ID_JOYPAD_LEFT) | (1u << RETRO_DEVICE_ID_JOYPAD_RIGHT);
        const quint32 k = m_keyMask & dirs;
        sx = ((k >> RETRO_DEVICE_ID_JOYPAD_RIGHT) & 1 ? 32767 : 0) - ((k >> RETRO_DEVICE_ID_JOYPAD_LEFT) & 1 ? 32767 : 0);
        sy = ((k >> RETRO_DEVICE_ID_JOYPAD_DOWN) & 1 ? 32767 : 0) - ((k >> RETRO_DEVICE_ID_JOYPAD_UP) & 1 ? 32767 : 0);
    }
    Core::get().setKeyStick(sx, sy);
    for (unsigned id = 0; id < 16; ++id) Core::get().setButton(id, (m >> id) & 1);
}

quint32 EmuWidget::macroMask() const {
    quint32 m = 0;
    for (int i = 0; i < 2; ++i) if (m_macroOn[i] && m_macroFn[i] >= 0) m |= 1u << m_macroFn[i];
    return m;
}

void EmuWidget::stepMacro(int i, int dir) {
    int idx = macroIndex(m_macroFn[i]);
    if (idx < 0) idx = 0;
    m_macroFn[i] = MACRO_FN[(idx + dir + NMACRO) % NMACRO];
    m_macroOn[i] = false;
    pushButtons();
}

void EmuWidget::releaseAll() {
    m_keyMask = 0; m_touchMask = 0; m_tpts.clear(); m_nat.clear(); m_relPts.clear();
    m_macroHeld[0] = m_macroHeld[1] = false;
    m_stickHeld[0] = m_stickHeld[1] = false; m_swapHeld = false;
    Core::get().setStick(0, 0, 0); Core::get().setStick(1, 0, 0);
    pushButtons();
}

// Gabungkan jari aktif + jari yang baru lepas (<= 60 ms). Layar mengirim jari kedua sebagai
// pasangan tekan/lepas beruntun; tanpa penahan ini tombol berkedip on/off.
void EmuWidget::refreshTouch() {
    const qint64 nowMs = m_clock.elapsed();
    for (int i = m_relPts.size() - 1; i >= 0; --i)
        if (m_relPts[i].second <= nowMs) m_relPts.removeAt(i);
    QList<QPoint> pts = m_tpts.values();
    for (int i = 0; i < m_relPts.size(); ++i) pts << m_relPts[i].first;
    applyTouch(pts);
}

void EmuWidget::frame() {              // pacing dengan catch-up agar kompensasi tick timer 15.6ms Symbian
    if (!m_relPts.isEmpty()) refreshTouch();
    qint64 now = (qint64)m_clock.elapsed() * 1000;
    qint64 step = (qint64)(1000000.0 / Core::get().fps());
    int caught = 0;
    while (now >= m_next && caught < 2) {
        Core::get().setWillRepeat(caught == 0 && now >= m_next + step);
        Core::get().runFrame();
        Core::get().setWillRepeat(false);
        ++m_fpsRun;
        ++caught;
        m_next += step;
        if (now - m_next > 100000) m_next = now;             // jangan mengejar ketertinggalan ekstrem
        now = (qint64)m_clock.elapsed() * 1000;
    }
    quint32 fc = Core::get().frameCount();                   // gambar ulang hanya jika ada frame baru
    if (fc != m_lastFc) {
        m_lastFc = fc;
        bool draw = true;
        if (m_fpsLock > 0 && !Core::get().lockCore()) {      // target bukan kelipatan bulat: batasi tampilan berdasarkan waktu (core tetap me-render semua frame)
            const double nowMs = (double)m_clock.elapsed(), period = 1000.0 / m_fpsLock;
            if (nowMs + 1.0 < m_nextDraw) draw = false;
            else m_nextDraw = (nowMs - m_nextDraw > period) ? nowMs + period : m_nextDraw + period;
        }
        if (draw) { ++m_fpsDraw; refresh(); }
    }
    if (m_showFps) {                                         // perbarui angka FPS tiap ~1 detik
        qint64 ms = now / 1000;
        if (m_fpsT == 0) { m_fpsT = ms; m_fpsRun = m_fpsDraw = 0; }
        else if (ms - m_fpsT >= 1000) {
            double sec = (ms - m_fpsT) / 1000.0;
            int run = (int)(m_fpsRun / sec + 0.5), drw = (int)(m_fpsDraw / sec + 0.5);
            m_fpsT = ms; m_fpsRun = m_fpsDraw = 0;
            QString t = (m_fpsLock > 0) ? QString("FPS %1  (game %2)").arg(drw).arg(run)   // Kunci FPS: tampilkan laju gambar, kecepatan game di kurung
                                        : QString("FPS %1  (gambar %2)").arg(run).arg(drw);
            if (t != m_fpsText) { m_fpsText = t; m_pmFps = QPixmap(); refresh(); }
        }
    }
    int wait = (int)((m_next - now) / 1000);
    m_t.setInterval(wait < 1 ? 1 : (wait > 20 ? 20 : wait));
}

// ---------- posisi tombol layar ----------
QRect EmuWidget::menuBtnRect() const {          // kanan, sedikit di bawah pojok atas
    int s = height() / 8;
    int w = s * 3 / 2, h = s * 2 / 3 + 6;
    return QRect(width() - 8 - w, 40, w, h).translated(m_off[G_MENU]);
}

QRect EmuWidget::padBtnRect() const {           // tengah bawah, di antara SELECT dan START
    int s = height() / 8;
    int bh = s * 2 / 3, pw = s * 9 / 10;
    return QRect(width() / 2 - pw / 2, height() - bh - 8, pw, bh).translated(m_off[G_PAD]);
}

QRect EmuWidget::groupRect(int g) const {
    if (g == G_MENU) return menuBtnRect();
    if (g == G_PAD)  return padBtnRect();
    if (g == G_DPAD) return ((m_swapMode != 0) && m_stickMode) ? m_stickRect[0] : m_dpadRect;
    if (g == G_LSTICK) return ((m_swapMode != 0) && m_stickMode) ? QRect() : m_stickRect[0];
    if (g == G_RSTICK) return m_stickRect[1];
    QRect r;
    foreach (const Btn& b, m_btns) if (b.grp == g) r = r.isNull() ? b.r : r.united(b.r);
    return r;
}

void EmuWidget::layoutButtons() {
    m_btns.clear();
    int W = width(), H = height();
    int base = H / 8;
    int s = base * (m_padSize == 0 ? 85 : (m_padSize == 2 ? 120 : 100)) / 100;
    int pad = 8;
    int dx = pad + s * 3 / 2, dy = H - pad - s * 3 / 2;   // D-pad kiri bawah
    Btn b;
    #define ADD(x,y,w,h,i,l,g,k,sy) b.r=QRect(x,y,w,h).translated(m_off[g]); b.id=i; b.label=l; b.grp=g; b.kind=k; b.sym=sy; m_btns<<b;
    const bool stickHere = (m_swapMode != 0) && m_stickMode;      // D-pad diganti analog kiri
    if (!stickHere) {
    ADD(dx - s*3/2, dy - s/2,   s, s, RETRO_DEVICE_ID_JOYPAD_LEFT,  "", G_DPAD, K_DPAD, 0)
    ADD(dx + s/2,   dy - s/2,   s, s, RETRO_DEVICE_ID_JOYPAD_RIGHT, "", G_DPAD, K_DPAD, 1)
    ADD(dx - s/2,   dy - s*3/2, s, s, RETRO_DEVICE_ID_JOYPAD_UP,    "", G_DPAD, K_DPAD, 2)
    ADD(dx - s/2,   dy + s/2,   s, s, RETRO_DEVICE_ID_JOYPAD_DOWN,  "", G_DPAD, K_DPAD, 3)
    }
    m_dpadRect = stickHere ? QRect() : QRect(dx - s*3/2, dy - s*3/2, s*3, s*3).translated(m_off[G_DPAD]);

    {   // analog: di dalam D-pad / tombol aksi, agak ke tengah
        const int d = s * 9 / 5, cx = dx + s * 3 / 2 + d / 2 - 6, cy = dy - s * 7 / 8;
        m_stickRect[0] = ((m_analog & 2) && !(m_swapMode != 0)) ? QRect(cx - d / 2, cy - d / 2, d, d).translated(m_off[G_LSTICK]) : QRect();
        m_stickRect[1] = (m_analog & 1) ? QRect(W - cx - d / 2, cy - d / 2, d, d).translated(m_off[G_RSTICK]) : QRect();
    }

    if (stickHere) {                                      // di posisi D-pad
        const int d = s * 12 / 5;
        m_stickRect[0] = QRect(dx - d / 2, dy - d / 2, d, d).translated(m_off[G_DPAD]);
    }
    if (m_swapMode == 2) {                                // kiri atas, di bawah FPS, sejajar tombol MENU, di atas L1
        const int hs = H / 8;
        ADD(8, 40, hs * 3 / 2, hs * 2 / 3 + 6, 102, m_stickMode ? "D-PAD" : "ANALOG", G_SWAP, K_SYS, 0)
    }

    int fx = W - pad - s * 3 / 2, fy = dy;                // tombol aksi kanan bawah
    ADD(fx - s*3/2, fy - s/2,   s, s, RETRO_DEVICE_ID_JOYPAD_Y, "", G_ACTION, K_FACE, SYM_SQUARE)
    ADD(fx + s/2,   fy - s/2,   s, s, RETRO_DEVICE_ID_JOYPAD_A, "", G_ACTION, K_FACE, SYM_CIRCLE)
    ADD(fx - s/2,   fy - s*3/2, s, s, RETRO_DEVICE_ID_JOYPAD_X, "", G_ACTION, K_FACE, SYM_TRI)
    ADD(fx - s/2,   fy + s/2,   s, s, RETRO_DEVICE_ID_JOYPAD_B, "", G_ACTION, K_FACE, SYM_CROSS)

    int bw = s * 6 / 5, bh = s * 2 / 3;
    int ly = H / 2 - bh - 4;
    ADD(pad,          ly,          bw, bh, RETRO_DEVICE_ID_JOYPAD_L,  "L1", G_L1, K_SHOULDER, 0)
    ADD(pad,          ly + bh + 4, bw, bh, RETRO_DEVICE_ID_JOYPAD_L2, "L2", G_L2, K_SHOULDER, 0)
    ADD(W - bw - pad, ly,          bw, bh, RETRO_DEVICE_ID_JOYPAD_R,  "R1", G_R1, K_SHOULDER, 0)
    ADD(W - bw - pad, ly + bh + 4, bw, bh, RETRO_DEVICE_ID_JOYPAD_R2, "R2", G_R2, K_SHOULDER, 0)

    int pw = base * 9 / 10;
    int gap = 6;
    int sw = base * 3 / 2, sh = base * 2 / 3;
    int by = H - sh - pad;
    ADD(W / 2 - pw / 2 - gap - sw, by, sw, sh, RETRO_DEVICE_ID_JOYPAD_SELECT, "SELECT", G_SELECT, K_SYS, 0)
    ADD(W / 2 + pw / 2 + gap,      by, sw, sh, RETRO_DEVICE_ID_JOYPAD_START,  "START",  G_START, K_SYS, 0)

    // Tombol makro (tap = tahan, tap lagi = lepas); id >= 100 supaya tidak ikut logika "tekan selama disentuh"
    int ms = s * 9 / 10;
    int selX = W / 2 - pw / 2 - gap - sw, staX = W / 2 + pw / 2 + gap, my = by - ms - 6;   // di atas SELECT & START (layar atas Nokia E6 rusak)
    if (m_macroFn[0] >= 0) { ADD(selX + (sw - ms) / 2, my, ms, ms, 100, "", G_MACRO1, K_MACRO, m_macroFn[0]) }
    if (m_macroFn[1] >= 0) { ADD(staX + (sw - ms) / 2, my, ms, ms, 101, "", G_MACRO2, K_MACRO, m_macroFn[1]) }
    #undef ADD
}

// ---------- gambar tombol (dirender sekali ke pixmap) ----------
void EmuWidget::drawFace(QPainter& p, const QRect& r, int sym, bool down) {
    QRectF c(r.adjusted(3, 3, -3, -3));
    p.setPen(QPen(QColor(255, 255, 255, 190), 2.0));
    p.setBrush(down ? QColor(255, 255, 255, 130) : QColor(16, 20, 34, 150));
    p.drawEllipse(c);
    QPointF m = c.center();
    qreal k = c.width() * 0.25;
    QColor col;
    switch (sym) {
    case SYM_TRI:    col = QColor(90, 235, 150);  break;
    case SYM_CIRCLE: col = QColor(255, 100, 100); break;
    case SYM_CROSS:  col = QColor(110, 170, 255); break;
    default:         col = QColor(255, 150, 210); break;
    }
    p.setPen(QPen(col, 3.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    if (sym == SYM_TRI) {
        QPointF pts[3] = { QPointF(m.x(), m.y() - k * 1.05), QPointF(m.x() - k * 1.1, m.y() + k * 0.85),
                           QPointF(m.x() + k * 1.1, m.y() + k * 0.85) };
        p.drawPolygon(pts, 3);
    } else if (sym == SYM_CIRCLE) {
        p.drawEllipse(m, k, k);
    } else if (sym == SYM_CROSS) {
        p.drawLine(QPointF(m.x() - k, m.y() - k), QPointF(m.x() + k, m.y() + k));
        p.drawLine(QPointF(m.x() + k, m.y() - k), QPointF(m.x() - k, m.y() + k));
    } else {
        p.drawRect(QRectF(m.x() - k * 0.95, m.y() - k * 0.95, k * 1.9, k * 1.9));
    }
}

void EmuWidget::drawShoulder(QPainter& p, const QRect& r, const char* label, bool down) {
    QRectF c(r.adjusted(2, 2, -2, -2));
    p.setPen(QPen(QColor(255, 255, 255, 190), 2.0));
    p.setBrush(down ? QColor(255, 255, 255, 130) : QColor(16, 20, 34, 150));
    p.drawRoundedRect(c, 12, 12);
    p.setFont(pxFont(18, true));
    p.setPen(Qt::white);
    p.drawText(r, Qt::AlignCenter, label);
}

void EmuWidget::drawSys(QPainter& p, const QRect& r, const char* label, bool down) {
    QRectF c(r.adjusted(2, 4, -2, -4));
    p.setPen(QPen(QColor(255, 255, 255, 190), 2.0));
    p.setBrush(down ? QColor(255, 255, 255, 130) : QColor(16, 20, 34, 150));
    p.drawRoundedRect(c, c.height() / 2, c.height() / 2);
    p.setFont(pxFont(14, true));
    p.setPen(Qt::white);
    p.drawText(r, Qt::AlignCenter, label);
}

// Tombol makro: gambar sesuai fungsinya + lencana "M1/M2"; cincin kuning tebal = sedang ditahan.
void EmuWidget::drawMacro(QPainter& p, const QRect& r, int fn, int idx, bool down) {
    int k = macroIndex(fn);
    if (fn == RETRO_DEVICE_ID_JOYPAD_A)      drawFace(p, r, SYM_CIRCLE, down);
    else if (fn == RETRO_DEVICE_ID_JOYPAD_X) drawFace(p, r, SYM_TRI, down);
    else if (fn == RETRO_DEVICE_ID_JOYPAD_B) drawFace(p, r, SYM_CROSS, down);
    else if (fn == RETRO_DEVICE_ID_JOYPAD_Y) drawFace(p, r, SYM_SQUARE, down);
    else drawShoulder(p, r, k >= 0 ? MACRO_SHORT[k] : "", down);
    QRectF c(r.adjusted(1, 1, -1, -1));
    p.setBrush(Qt::NoBrush);
    if (down) p.setPen(QPen(QColor(255, 220, 60), 3.5));
    else      p.setPen(QPen(QColor(255, 220, 60, 150), 1.5, Qt::DashLine));
    p.drawEllipse(c);
    p.setFont(pxFont(11, true));
    p.setPen(QColor(255, 235, 140));
    p.drawText(r.adjusted(3, 1, 0, 0), Qt::AlignLeft | Qt::AlignTop, idx == 0 ? "M1" : "M2");
}

void EmuWidget::drawPill(QPainter& p, const QRect& r, const QString& text, int px) {
    p.setPen(QPen(QColor(255, 255, 255, 200), 1.5));
    p.setBrush(QColor(16, 20, 34, 170));
    p.drawRoundedRect(QRectF(r), r.height() / 2.0, r.height() / 2.0);
    p.setFont(pxFont(px, true));
    p.setPen(Qt::white);
    p.drawText(r, Qt::AlignCenter, text);
}

void EmuWidget::drawDpadBase(QPainter& p, const QRect& r) {   // r: kotak 3s x 3s
    qreal s3 = r.width(), s = s3 / 3.0;
    QPainterPath path;
    path.addRoundedRect(QRectF(0, s, s3, s), s * 0.28, s * 0.28);
    path.addRoundedRect(QRectF(s, 0, s, s3), s * 0.28, s * 0.28);
    path = path.simplified();
    p.setPen(QPen(QColor(255, 255, 255, 190), 2.0));
    p.setBrush(QColor(16, 20, 34, 150));
    p.drawPath(path);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(255, 255, 255, 40));
    p.drawEllipse(QPointF(s * 1.5, s * 1.5), s * 0.2, s * 0.2);
    p.setBrush(QColor(255, 255, 255, 210));
    qreal k = s * 0.2;
    QPointF u[3] = { QPointF(s*1.5, s*0.5 - k), QPointF(s*1.5 - k, s*0.5 + k*0.6), QPointF(s*1.5 + k, s*0.5 + k*0.6) };
    QPointF d[3] = { QPointF(s*1.5, s*2.5 + k), QPointF(s*1.5 - k, s*2.5 - k*0.6), QPointF(s*1.5 + k, s*2.5 - k*0.6) };
    QPointF l[3] = { QPointF(s*0.5 - k, s*1.5), QPointF(s*0.5 + k*0.6, s*1.5 - k), QPointF(s*0.5 + k*0.6, s*1.5 + k) };
    QPointF rr[3] = { QPointF(s*2.5 + k, s*1.5), QPointF(s*2.5 - k*0.6, s*1.5 - k), QPointF(s*2.5 - k*0.6, s*1.5 + k) };
    p.drawPolygon(u, 3); p.drawPolygon(d, 3); p.drawPolygon(l, 3); p.drawPolygon(rr, 3);
}

// Transparansi tombol dihitung SEKALI di sini (bukan setiap frame di paintEvent).
// Seluruh gambar tombol dikalikan 'op' sebagai satu kelompok, jadi tampilannya sama
// persis dengan setOpacity(op) + drawPixmap, hanya saja tanpa biaya blending tambahan per frame.
static QPixmap bakeOpacity(const QPixmap& src, qreal op) {
    if (op >= 0.999) return src;
    QPixmap out(src.size());
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setCompositionMode(QPainter::CompositionMode_Source);
    p.setOpacity(op);
    p.drawPixmap(0, 0, src);
    return out;
}

void EmuWidget::buildPadPixmaps() {
    m_pmIdle.clear(); m_pmDown.clear();
    if (width() <= 0 || height() <= 0) return;
    const qreal op   = m_editing ? 0.9 : PADOP[m_padOpIdx];   // sama seperti sebelumnya
    const qreal opDn = qMin((qreal)1.0, (qreal)(op + 0.3));   // tombol ditekan sedikit lebih pekat
    for (int i = 0; i < m_btns.size(); ++i) {
        const Btn& b = m_btns[i];
        QRect r0(0, 0, b.r.width(), b.r.height());
        QPixmap a(b.r.size()), d(b.r.size());
        a.fill(Qt::transparent); d.fill(Qt::transparent);
        {
            QPainter pa(&a), pd(&d);
            pa.setRenderHint(QPainter::Antialiasing, true);
            pd.setRenderHint(QPainter::Antialiasing, true);
            if (b.kind == K_FACE)          { drawFace(pa, r0, b.sym, false);  drawFace(pd, r0, b.sym, true); }
            else if (b.kind == K_SHOULDER) { drawShoulder(pa, r0, b.label, false); drawShoulder(pd, r0, b.label, true); }
            else if (b.kind == K_SYS)      { drawSys(pa, r0, b.label, false); drawSys(pd, r0, b.label, true); }
            else if (b.kind == K_MACRO)    { drawMacro(pa, r0, b.sym, b.id - 100, false); drawMacro(pd, r0, b.sym, b.id - 100, true); }
            else {
                pd.setPen(Qt::NoPen);
                pd.setBrush(QColor(255, 255, 255, 130));
                pd.drawRoundedRect(QRectF(r0.adjusted(3, 3, -3, -3)), 9, 9);
            }
        }
        m_pmIdle << bakeOpacity(a, op); m_pmDown << bakeOpacity(d, opDn);
    }
    for (int i = 0; i < 2; ++i) {
        m_pmKnob[i] = QPixmap();
        if (m_stickRect[i].isNull()) continue;
        const int k = qRound(m_stickRect[i].width() * 0.45);
        QPixmap kn(k, k); kn.fill(Qt::transparent);
        {
            QPainter q(&kn); q.setRenderHint(QPainter::Antialiasing, true);
            q.setPen(Qt::NoPen); q.setBrush(QColor(200, 200, 210)); q.drawEllipse(0, 0, k, k);
            q.setPen(QColor(30, 30, 30)); q.setFont(pxFont(14, true));
            q.drawText(kn.rect(), Qt::AlignCenter, i == 0 ? "L" : "R");
        }
        m_pmKnob[i] = bakeOpacity(kn, qMin((qreal)1.0, (qreal)(op + 0.2)));
    }
    QPixmap base(m_dpadRect.isNull() ? QSize() : m_dpadRect.size());
    if (!base.isNull()) {
    base.fill(Qt::transparent);
        QPainter pb(&base);
        pb.setRenderHint(QPainter::Antialiasing, true);
        drawDpadBase(pb, QRect(QPoint(0, 0), m_dpadRect.size()));
    }
    m_dpadBase = base.isNull() ? QPixmap() : bakeOpacity(base, op);
    QRect pr = padBtnRect(), mr = menuBtnRect();
    m_pmPad = QPixmap(pr.size());  m_pmPad.fill(Qt::transparent);
    m_pmMenu = QPixmap(mr.size()); m_pmMenu.fill(Qt::transparent);
    {
        QPainter pp(&m_pmPad);  pp.setRenderHint(QPainter::Antialiasing, true);
        drawPill(pp, QRect(QPoint(0, 0), pr.size()), "PAD", 14);
        QPainter pm(&m_pmMenu); pm.setRenderHint(QPainter::Antialiasing, true);
        drawPill(pm, QRect(QPoint(0, 0), mr.size()), "MENU", 15);
    }
    m_pmPad  = bakeOpacity(m_pmPad,  op);
    m_pmMenu = bakeOpacity(m_pmMenu, op);
}

// ---------- menu ----------
QString EmuWidget::pageTitle() const {
    if (m_page == 6) return "CPU";
    if (m_page == 7) return "Layar & gambar";
    if (m_page == 1) return "Video";
    if (m_page == 2) return "Audio";
    if (m_page == 3) return "Atur tombol";
    if (m_page == 4) return "Atur tombol fisik";
    if (m_page == 5) return "Atur tombol layar";
    return "Menu";
}

void EmuWidget::layoutMenu() {
    m_items.clear();
    QList<int> ids;
    if (m_page == 0) {
        ids << MI_RESUME << MI_SAVE << MI_LOAD << MI_SLOT << MI_CPU << MI_VIDEO << MI_AUDIO << MI_CONTROLS << MI_EXIT;
    } else if (m_page == 6) {
        ids << MI_DRC << MI_CLOCK << MI_CDTURBO << MI_GLF << MI_SCANLVL << MI_VSYNC << MI_NOBLEND << MI_SINTERP << MI_FASTGPU << MI_LOG << MI_BACK;
    } else if (m_page == 1) {
        ids << MI_VIEW << MI_FILTER << MI_SCREEN << MI_ASKIP << MI_SKIP << MI_FPSLOCK << MI_FPS << MI_BOOT << MI_LIGHT << MI_BLEND << MI_BACK;
    } else if (m_page == 7) {
        ids << MI_ASPECT << MI_INTSCALE << MI_DITHER << MI_DEINT << MI_BACK;
    } else if (m_page == 2) {
        ids << MI_VOLP << MI_VOL << MI_STRETCH << MI_BACK;
    } else if (m_page == 3) {
        ids << MI_KEYS << MI_PADMENU << MI_BACK;
    } else if (m_page == 4) {
        for (int i = 0; i < NACT; ++i) ids << (MI_KEY0 + i);
        ids << MI_KEYRESET << MI_BACK;
    } else {
        ids << MI_PADON << MI_ANALOG << MI_SWAP << MI_PADSIZE << MI_PADOP << MI_MACRO1 << MI_MACRO2 << MI_PADEDIT << MI_PADRESET << MI_BACK;
    }
    int W = width(), H = height();
    int n = ids.size();
    int cols = (m_page == 4) ? 2 : 1;
    int rows = (n + cols - 1) / cols;
    int rh = qMin(H / (rows + 2), 46);
    int total = rh * rows;
    int pw = W * 9 / 10;
    int x = (W - pw) / 2;
    int y0 = qMax(34, (H - total - 78) / 2 + 34);   // judul panel tidak terpotong
    int colW = (pw - 16) / cols;
    for (int i = 0; i < n; ++i) {
        int col = i / rows, row = i % rows;
        Item it; it.id = ids[i];
        it.r = QRect(x + 8 + col * colW, y0 + row * rh, colW - (cols > 1 ? 4 : 0), rh - 4);
        m_items << it;
    }
    if (m_sel >= n) m_sel = 0;
}

QString EmuWidget::itemText(int id) const {
    if (id >= MI_KEY0 && id < MI_KEY0 + NACT) {
        int a = id - MI_KEY0;
        if (m_waitAct == a) return QString(ACTS[a].name) + ": tekan tombol...";
        return QString(ACTS[a].name) + ": " + keysText(ACTS[a].id);
    }
    switch (id) {
    case MI_RESUME:   return "Lanjutkan game";
    case MI_SAVE:     return QString("Simpan state (slot ") + QString::number(m_slot) + ")";
    case MI_LOAD:     return QString("Muat state (slot ") + QString::number(m_slot) + ")" +
                             (QFile::exists(Core::get().statePath(m_slot)) ? "" : " - kosong");
    case MI_SLOT:     return QString("Slot state: ") + QString::number(m_slot);
    case MI_CPU:      return "CPU  >";
    case MI_GLF:      return QString("Filter GPU OpenGL ES: ") + (m_glFilter == 0 ? "Bilinear" : m_glFilter == 1 ? "Nearest-neighbor" : m_glFilter == 2 ? "Scanlines" : m_glFilter == 3 ? "Sharp Bilinear" : "CRT ringan");
    case MI_FPSLOCK:  return QString("Kunci FPS: ") + (m_fpsLock > 0 ? QString::number(m_fpsLock) + " FPS" : QString("OFF"));
    case MI_DITHER:   return QString("Dithering: ") + (m_dither ? "PS1 Asli (Unscaled)" : "True Color");
    case MI_DEINT:    return QString("Deinterlacing Mode: ") + (m_deint == 0 ? "Progressive (Optimal)" : m_deint == 1 ? "Blend (Blur)" : m_deint == 2 ? "Bob" : "Disabled (Flickering)");
    case MI_SCREEN:   return "Layar & gambar  >";
    case MI_ASPECT:   return QString("Aspect Ratio: ") + (m_aspect == 0 ? "Asli PSX" : m_aspect == 1 ? "4:3" : "16:9");
    case MI_INTSCALE: return QString("Integer Scaling: ") + (m_intScale ? "ON" : "OFF");
    case MI_CDTURBO:  return QString("Percepatan CD: ") + (!Core::get().queried("pcsx_rearmed_cd_turbo") ? "tidak didukung core" : m_cdTurbo ? "ON" : "OFF");
    case MI_SCANLVL:  return QString("Level Scanlines: ") + QString::number(m_glScanLvl) + "/5";
    case MI_VSYNC:    return QString("Vsync: ") + (m_vsync ? "ON" : "OFF");
    case MI_NOBLEND:  return QString("Gambar 16-bit tanpa blending: ") + (m_noBlend ? "ON" : "OFF");
    case MI_LOG:      return QString("Log: ") + (m_logMode == 0 ? "ON" : m_logMode == 1 ? "ON + Tampilkan" : "OFF");
    case MI_SINTERP:  return QString("Interpolasi suara simple: ") + (m_simpleSnd ? "ON" : "OFF");
    case MI_VIDEO:    return "Video  >";
    case MI_AUDIO:    return "Audio  >";
    case MI_CONTROLS: return "Atur tombol  >";
    case MI_EXIT:     return "Keluar ke daftar game";
    case MI_VIEW: {
        const char* v[6] = { "VGA (CPU 16-bit)", "VGA (CPU 16-bit)", "VGA (CPU 16-bit)", "Native (CPU 16-bit)", "Native (CPU 16-bit)", "OpenGL ES (GPU 16-bit)" };
        return QString("Tampilan: ") + v[m_view] + ((m_view == 5 && !m_gpuErr.isEmpty()) ? " (" + m_gpuErr + ")" : QString()); }
    case MI_FILTER:   return QString("Filter: ") + fltName(m_filter);
    case MI_DRC:      return QString("Dynarec CPU: ") + (!Core::get().dynarecSupported() ? "tidak tersedia" : (Core::get().dynarec() ? "ON" : (Core::get().dynarecCrashed() ? "OFF (crash terdeteksi)" : "OFF")));
    case MI_CLOCK:    return QString("CPU Clock PSX: ") + QString::number(Core::get().cpuClock()) + "%";
    case MI_ASKIP:    return QString("Frameskip Auto: ") + (m_autoSkip ? "ON" : "OFF");
    case MI_SKIP: {
        const char* n[5] = { "Mati", "1", "2", "3", "1.5" };
        return QString("Frameskip: ") + n[m_skip]; }
    case MI_FASTGPU:  return QString("Render cepat: ") + (m_fastGpu ? "ON" : "OFF");
    case MI_FPS:      return QString("Tampilkan FPS: ") + (m_showFps ? "ON" : "OFF");
    case MI_BOOT:     return QString("Logo BIOS*: ") + (m_bootlogo ? "ON" : "OFF");
    case MI_LIGHT:    return QString("Pencahayaan warna: ") + (m_light ? "ON" : "OFF");
    case MI_BLEND:    return QString("Transparansi (blending): ") + (m_blend ? "ON" : "OFF");
    case MI_STRETCH:  return QString("Time-stretch (WSOLA): ") + (m_stretch ? "ON" : "OFF");
    case MI_VOL:      return QString("Volume: ") + QString::number(m_vol) + "%";
    case MI_VOLP:     return QString("Tingkat suara: ") + (m_vol == 0 ? "Mati" : m_vol == 10 ? "Kecil" : m_vol == 25 ? "Sedang" : m_vol == 50 ? "Tinggi" : "Manual");
    case MI_KEYS:     return "Atur tombol fisik  >";
    case MI_PADMENU:  return "Atur tombol layar  >";
    case MI_SWAP:     return QString("Dpad jadi analog kiri: ") + (m_swapMode == 0 ? "OFF" : m_swapMode == 1 ? "ON" : "ON + Tombol");
    case MI_ANALOG: {
        static const char* an[4] = { "None", "Kanan saja", "Kiri saja", "Kanan & Kiri" };
        return QString("Tombol analog: ") + an[m_analog]; }
    case MI_PADON:    return QString("Tombol layar: ") + (m_padMode == 0 ? "ON" : m_padMode == 1 ? "ON + Sembunyikan" : "OFF");
    case MI_PADSIZE: {
        const char* n[3] = { "Kecil", "Sedang", "Besar" };
        return QString("Ukuran tombol: ") + n[m_padSize]; }
    case MI_PADOP:    return QString("Transparansi tombol: ") + QString::number((int)(PADOP[m_padOpIdx] * 100 + 0.5)) + "%";
    case MI_MACRO1:
    case MI_MACRO2: {
        int i = (id == MI_MACRO1) ? 0 : 1, k = macroIndex(m_macroFn[i]);
        return QString("Tombol makro ") + QString::number(i + 1) + ": " + (k >= 0 ? MACRO_NAME[k] : "Mati") + (m_macroFn[i] >= 0 ? " (tap=tahan)" : ""); }
    case MI_PADEDIT:  return "Atur posisi tombol  >";
    case MI_PADRESET: return "Reset posisi tombol";
    case MI_BACK:     return "<  Kembali";
    case MI_KEYRESET: return "Kembalikan default";
    }
    return QString();
}

void EmuWidget::openMenu() {
    if (m_menuOpen) return;
    m_menuOpen = true; m_msg.clear(); m_waitAct = -1;
    m_t.stop();
    releaseAll();
    goPage(0, 0);
}

void EmuWidget::closeMenu() {
    if (!m_menuOpen) return;
    m_menuOpen = false; m_msg.clear(); m_waitAct = -1;
    m_navT.stop(); m_navKey = 0;
    saveSettings();
    m_next = (qint64)m_clock.elapsed() * 1000;
    m_fpsT = 0;
    m_t.start(1);
    refresh();
}

void EmuWidget::goPage(int page, int sel) {
    m_page = page; m_sel = sel; m_waitAct = -1; m_msg.clear();
    layoutMenu();
    refresh();
}

void EmuWidget::backPage() {
    if (m_page == 7) goPage(1, 2);
    else if (m_page == 6) goPage(0, 4);
    else if (m_page == 1) goPage(0, 5);
    else if (m_page == 2) goPage(0, 6);
    else if (m_page == 3) goPage(0, 7);
    else if (m_page == 4) goPage(3, 0);
    else if (m_page == 5) goPage(3, 1);
}

void EmuWidget::togglePad() {
    if (m_padMode == 2) return;                     // OFF hanya bisa diubah dari menu
    m_padMode = (m_padMode == 0) ? 1 : 0;           // tombol PAD: tampilkan / sembunyikan
    m_showPad = (m_padMode == 0);
    if (!m_showPad) { m_macroOn[0] = m_macroOn[1] = false; releaseAll(); }
    saveSettings();
    refresh();
}

void EmuWidget::resetOffsets() {
    for (int g = 0; g < G_COUNT; ++g) m_off[g] = QPoint(0, 0);
    layoutButtons();
}

void EmuWidget::activate(int id) {
    if (id >= MI_KEY0 && id < MI_KEY0 + NACT) {
        m_waitAct = id - MI_KEY0; m_msg.clear();
        refresh(); return;
    }
    switch (id) {
    case MI_RESUME:   closeMenu(); return;
    case MI_SAVE:
        m_msg = Core::get().saveState(m_slot) ? QString("State disimpan di slot ") + QString::number(m_slot)
                                              : QString("Gagal menyimpan state");
        refresh(); return;
    case MI_LOAD:
        if (Core::get().loadState(m_slot)) { closeMenu(); }
        else m_msg = QString("Slot ") + QString::number(m_slot) + " kosong / gagal dimuat";
        refresh(); return;
    case MI_SLOT:     m_slot = m_slot % 5 + 1; m_msg.clear(); break;
    case MI_CPU:      goPage(6, 0); return;
    case MI_GLF:      stepGlFilter(1); break;
    case MI_FPSLOCK:  stepFpsLock(1); break;
    case MI_DITHER:   m_dither ^= 1; break;
    case MI_SCREEN:   goPage(7, 0); return;
    case MI_ASPECT:   m_aspect = (m_aspect + 1) % 3; break;
    case MI_INTSCALE: m_intScale = !m_intScale; break;
    case MI_CDTURBO:  if (Core::get().queried("pcsx_rearmed_cd_turbo")) m_cdTurbo = !m_cdTurbo; break;
    case MI_DEINT:    m_deint = (m_deint + 1) % 4; break;
    case MI_SCANLVL:
        if (!scanLvlOn()) { m_msg = "Aktif bila Tampilan = OpenGL ES dan Filter GPU = Scanlines"; refresh(); return; }
        m_glScanLvl = m_glScanLvl % 5 + 1; m_msg.clear(); break;
    case MI_VSYNC:    m_vsync = !m_vsync; break;
    case MI_NOBLEND:  m_noBlend = !m_noBlend; break;
    case MI_SINTERP:  m_simpleSnd = !m_simpleSnd; break;
    case MI_LOG:      m_logMode = (m_logMode + 1) % 3; m_showLog = (m_logMode == 1); npsx_log_enable(m_logMode != 2); break;
    case MI_VIDEO:    goPage(1, 0); return;
    case MI_AUDIO:    goPage(2, 0); return;
    case MI_CONTROLS: goPage(3, 0); return;
    case MI_KEYS:     goPage(4, 0); return;
    case MI_PADMENU:  goPage(5, 0); return;
    case MI_BACK:     backPage(); return;
    case MI_KEYRESET:
        defaultKeys(); saveKeys();
        m_msg = "Tombol dikembalikan ke default";
        refresh(); return;
    case MI_PADEDIT:  beginEdit(); return;
    case MI_PADRESET:
        resetOffsets(); saveSettings();
        m_msg = "Posisi tombol layar direset";
        refresh(); return;
    case MI_SWAP:     m_swapMode = (m_swapMode + 1) % 3; m_stickMode = (m_swapMode == 1); releaseAll(); layoutButtons(); buildPadPixmaps(); break;
    case MI_ANALOG:   m_analog = (m_analog + 1) % 4; releaseAll(); layoutButtons(); buildPadPixmaps(); break;
    case MI_PADON:    m_padMode = (m_padMode + 1) % 3; m_showPad = (m_padMode == 0); if (!m_showPad) { m_macroOn[0] = m_macroOn[1] = false; releaseAll(); } break;
    case MI_MACRO1:   stepMacro(0, 1); layoutButtons(); buildPadPixmaps(); break;
    case MI_MACRO2:   stepMacro(1, 1); layoutButtons(); buildPadPixmaps(); break;
    case MI_PADSIZE:  m_padSize = (m_padSize + 1) % 3; layoutButtons(); buildPadPixmaps(); break;
    case MI_PADOP:    m_padOpIdx = (m_padOpIdx + 1) % 4; buildPadPixmaps(); break;
    case MI_STRETCH:  m_stretch = !m_stretch; break;
    case MI_VOL:      m_vol = m_vol >= 400 ? 0 : stepVol(m_vol, 1); break;
    case MI_VOLP:     m_vol = m_vol < 10 ? 10 : m_vol < 25 ? 25 : m_vol < 50 ? 50 : 10; break;
    case MI_VIEW:     m_view = (m_view + 1) % 6; while (m_view == 1 || m_view == 2 || m_view == 4) ++m_view; m_gpuErr.clear(); break;   // 1 & 2 dihapus: 0 = VGA (CPU 16-bit); 4 (Native 32-bit) dihapus
    case MI_FILTER:   stepFilter(1); break;
    case MI_LIGHT:    m_light = !m_light; break;
    case MI_BLEND:    m_blend = !m_blend; break;
    case MI_FASTGPU:  m_fastGpu = !m_fastGpu; break;
    case MI_FPS:      m_showFps = !m_showFps; m_fpsT = 0; m_pmFps = QPixmap(); break;
    case MI_BOOT:     m_bootlogo = !m_bootlogo; break;
    case MI_ASKIP:    m_autoSkip = !m_autoSkip; if (m_autoSkip) m_skip = 1; break;
    case MI_SKIP: {   // Auto ON: maksimum 1, 1.5, 2, 3; Auto OFF: Mati, 1, 1.5, 2, 3
        static const int ORDER[5] = { 0, 1, 4, 2, 3 };       // Auto OFF: Mati, 1, 1.5, 2, 3
        static const int AORDER[4] = { 1, 4, 2, 3 };         // Auto ON : 1, 1.5, 2, 3
        const int* o = m_autoSkip ? AORDER : ORDER; const int n = m_autoSkip ? 4 : 5;
        int k = 0; while (k < n && o[k] != m_skip) ++k;
        m_skip = o[(k + 1) % n];
        break; }
    case MI_CLOCK:    Core::get().setCpuClock(stepCpuClock(Core::get().cpuClock(), 1)); break;
    case MI_DRC:      Core::get().setDynarec(!Core::get().dynarec()); break;
    case MI_EXIT:     saveSettings(); stop(); emit exited(); return;
    }
    applySettings();
    saveSettings();
    refresh();
}

void EmuWidget::menuTap(const QPoint& pos) {
    if (m_hit.isValid() && m_hit.elapsed() < 250) return;
    if (m_waitAct >= 0) { m_hit.start(); m_waitAct = -1; refresh(); return; }
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_items[i].r.contains(pos)) {
            m_hit.start(); m_sel = i;
            if (m_items[i].id == MI_FILTER && pos.x() < m_items[i].r.left() + m_items[i].r.width() / 3) {
                stepFilter(-1); applySettings(); saveSettings(); refresh();     // ketuk kiri = filter sebelumnya
                return;
            }
            activate(m_items[i].id); return;
        }
    }
}

bool EmuWidget::hitUtility(const QPoint& pos) {
    if (m_padMode == 2) return false;               // OFF: sentuhan di layar game diabaikan
    bool inMenu = menuBtnRect().adjusted(-8, -8, 8, 8).contains(pos);
    bool inPad  = padBtnRect().adjusted(-4, -4, 4, 4).contains(pos);
    if (!inMenu && !inPad) return false;
    if (m_hit.isValid() && m_hit.elapsed() < 300) return true;
    m_hit.start();
    if (inMenu) openMenu(); else togglePad();
    return true;
}

// ---------- editor posisi tombol layar ----------
QRect EmuWidget::editDoneRect() const  { return QRect(width() / 2 - 130, height() / 2 - 21, 124, 42); }
QRect EmuWidget::editResetRect() const { return QRect(width() / 2 + 6, height() / 2 - 21, 124, 42); }

void EmuWidget::beginEdit() {
    m_navT.stop(); m_navKey = 0;
    m_menuOpen = false; m_editing = true; m_dragGrp = -1;
    releaseAll();
    layoutButtons();
    buildPadPixmaps();            // mode edit memakai opasitas 90%
    refresh();
}

void EmuWidget::endEdit() {
    m_editing = false; m_dragGrp = -1;
    buildPadPixmaps();            // kembali ke opasitas dari pengaturan
    saveSettings();
    m_menuOpen = true;
    goPage(5, 3);
}

void EmuWidget::clampGroup(int g) {
    QRect r = groupRect(g);
    int dx = 0, dy = 0;
    if (r.left() < 0) dx = -r.left();
    if (r.right() > width() - 1) dx = (width() - 1) - r.right();
    if (r.top() < 0) dy = -r.top();
    if (r.bottom() > height() - 1) dy = (height() - 1) - r.bottom();
    if (dx || dy) { m_off[g] += QPoint(dx, dy); layoutButtons(); }
}

void EmuWidget::editPress(const QPoint& pos) {
    bool done = editDoneRect().contains(pos), reset = editResetRect().contains(pos);
    if (done || reset) {
        if (m_hit.isValid() && m_hit.elapsed() < 300) return;
        m_hit.start();
        if (done) endEdit(); else { resetOffsets(); refresh(); }
        return;
    }
    m_dragGrp = -1;
    for (int g = G_COUNT - 1; g >= 0; --g) {
        if (!groupRect(g).isNull() && groupRect(g).adjusted(-8, -8, 8, 8).contains(pos)) {
            m_dragGrp = g; m_dragStart = pos; m_dragOff0 = m_off[g];
            break;
        }
    }
    refresh();
}

void EmuWidget::editMove(const QPoint& pos) {
    if (m_dragGrp < 0) return;
    m_off[m_dragGrp] = m_dragOff0 + (pos - m_dragStart);
    layoutButtons();
    clampGroup(m_dragGrp);
    refresh();
}

void EmuWidget::editRelease() {
    if (m_dragGrp >= 0) saveSettings();
    m_dragGrp = -1;
    refresh();
}

void EmuWidget::stepFilter(int dir) {
    m_filter = (m_filter + dir + FLT_COUNT) % FLT_COUNT;
    m_fimgEff = -1;                                  // buang cache hasil filter
    m_msg.clear();
}

// Mengembalikan gambar yang siap digambar ke targetRect (hasil filter di-cache per frame).
const QImage* EmuWidget::filtered(const QImage& f, const QSize& tsz, bool& smooth) {
    smooth = false;
    if (m_filter == FLT_NONE) return &f;
    int ow = 0, oh = 0;
    int eff = fltPlan(m_filter, f.width(), f.height(), tsz.width(), tsz.height(), &ow, &oh);
    if (eff == FLT_NONE || eff == FLT_NEAREST) return &f;      // nearest: Qt meregangkan tanpa penghalusan
    smooth = fltSmooth(eff) && (ow != tsz.width() || oh != tsz.height());
    quint32 fc = Core::get().frameCount();
    if (!m_fimg.isNull() && fc == m_fimgFc && eff == m_fimgEff && f.size() == m_fimgSrc && tsz == m_fimgTgt)
        return &m_fimg;
    QImage conv; const QImage* s = &f;
    if (f.format() != QImage::Format_RGB32) { conv = f.convertToFormat(QImage::Format_RGB32); s = &conv; }
    if (m_fimg.isNull() || m_fimg.width() != ow || m_fimg.height() != oh || m_fimg.format() != QImage::Format_RGB32)
        m_fimg = QImage(ow, oh, QImage::Format_RGB32);
    fltRun(eff, (const unsigned*)s->scanLine(0), s->bytesPerLine() / 4, s->width(), s->height(),
           (unsigned*)m_fimg.bits(), m_fimg.bytesPerLine() / 4, ow, oh);
    m_fimgFc = fc; m_fimgEff = eff; m_fimgSrc = f.size(); m_fimgTgt = tsz;
    return &m_fimg;
}

QRect EmuWidget::targetRect(const QImage& f) const {
    QSize sz = f.size();
    if (m_view < 3 || m_view == 5 || sz.width() > width() || sz.height() > height()) {
        const int k = qMin(width() / sz.width(), height() / sz.height());
        if (m_intScale && k >= 1) {
            sz = QSize(sz.width() * k, sz.height() * k);    // kelipatan bulat, piksel rata
        } else {
            if (m_aspect == 1) sz = QSize(4, 3);
            else if (m_aspect == 2) sz = QSize(16, 9);
            sz.scale(size(), Qt::KeepAspectRatio);
        }
    }
    return QRect(QPoint((width() - sz.width()) / 2, (height() - sz.height()) / 2), sz);
}

static bool g_glLog = false;   // catat tahap gambar GPU pada 3 gambar pertama (diagnosis crash)

void EmuWidget::paintEvent(QPaintEvent*) {
#ifdef NPSX_GL
    if (m_gl && m_gl->isVisible()) { QPainter p(this); paintScene(p, false); return; }   // tertutup permukaan GL: jangan dihitung
#endif
    ProfScope prof(PROF_DRAW);
    QPainter p(this);
    paintScene(p, false);
}

void EmuWidget::glGuardOff() {
    if (!m_gpuGuard) return;
    m_gpuGuard = false;
    QSettings s("NRetro", "NPSX"); s.remove("gpuguard"); s.sync();
    npsx_log("GPU: gambar pertama aman, penanda crash dihapus");
}

void EmuWidget::glFailed() {
    m_gpuGuard = false;
    { QSettings st("NRetro", "NPSX"); st.remove("gpuguard"); st.sync(); }
    m_view = 0; m_gpuErr = "GL tidak berfungsi";
    saveSettings();
    applySettings();                  // syncGl() membuang permukaan GL; EmuWidget digambar lagi oleh CPU
    update();
}

// Permukaan GL minta dibangun ulang (EGL hilang) atau terdeteksi putih terus: buat GlSurface baru. Maksimal 3x per 15 detik,
// selebihnya kembali ke mode CPU (tanpa keluar aplikasi).
void EmuWidget::glRebuild() {
#ifdef NPSX_GL
    if (m_view != 5 || !Core::get().running()) return;   // permintaan basi (game sudah keluar): jangan buat permukaan baru di daftar game. (m_t berhenti saat menu terbuka, jadi bukan itu penandanya)
    if (!m_glLastRebuild.isValid() || m_glLastRebuild.elapsed() > 15000) m_glRebuilds = 0;
    m_glLastRebuild.start();
    if (++m_glRebuilds > 3) { npsx_log("GL: bangun ulang gagal berulang, kembali ke mode CPU"); glFailed(); return; }
    npsx_log("GL: membuat permukaan baru #%d", m_glRebuilds);
    npsxKillGl(m_gl, true);
    syncGl();
    update();
#endif
}

void EmuWidget::glWatch() {
#ifdef NPSX_GL
    if (m_view != 5 || !m_gl || !Core::get().running()) return;
#ifdef NPSX_EGL
    if (m_gl->okSwaps() == 0) { npsx_log("GL: 3 detik tanpa gambar, bangun ulang"); glRebuild(); }
#endif
#endif
}

void EmuWidget::refresh() {
#ifdef NPSX_GL
    if (m_gl && m_gl->isVisible()) { m_gl->update(); return; }
#endif
    update();
}

void EmuWidget::glPaint(QPaintDevice* dev) {
#ifdef NPSX_GL
    ProfScope prof(PROF_DRAW);
    QPainter p(dev);
    static bool logged = false;
    if (!logged && p.paintEngine()) {
        logged = true;
        npsx_log("GPU paint engine = %d (%s)", (int)p.paintEngine()->type(),
                 p.paintEngine()->type() == QPaintEngine::OpenGL2 ? "OpenGL ES 2.0" : "OpenGL ES 1.x");
    }
    static int pn = 0;
    g_glLog = (pn < 3); ++pn;
    if (g_glLog) npsx_log("GL gambar #%d: mulai", pn);
    paintScene(p, true);
    if (g_glLog) npsx_log("GL gambar #%d: end/swap", pn);
    p.end();
    if (g_glLog) npsx_log("GL gambar #%d: selesai", pn);
    g_glLog = false;
    if (m_gpuGuard) QTimer::singleShot(800, this, SLOT(glGuardOff()));   // gambar pertama sukses: lepas penanda crash
#else
    Q_UNUSED(dev);
#endif
}

void EmuWidget::syncGl() {
    m_gpu = (m_view == 5);
#ifdef NPSX_GL
    if (m_gpu) {
        if (!m_gl) {
            if (!QGLFormat::hasOpenGL()) { m_gpu = false; m_view = 0; m_gpuErr = "tidak tersedia"; return; }
            { QSettings s("NRetro", "NPSX"); s.setValue("gpuguard", true); s.sync(); }   // penanda: hapus setelah gambar pertama
            m_gpuGuard = true;
            QGLFormat fmt = QGLFormat::defaultFormat();
            fmt.setSampleBuffers(false);
            GlSurface* g = new GlSurface(this, fmt);
            if (!g->isValid()) {
                delete g;
                m_gpu = false; m_view = 0; m_gpuErr = "gagal dibuat"; m_gpuGuard = false;
                QSettings s("NRetro", "NPSX"); s.remove("gpuguard"); s.sync();
                npsx_log("GPU OpenGL ES: konteks tidak valid, kembali ke CPU");
                return;
            }
            m_gl = g;
            QTimer::singleShot(3000, this, SLOT(glWatch()));   // layar putih terus (tidak ada gambar berhasil)? bangun ulang
#ifdef NPSX_GLRAW
            npsx_log("GPU OpenGL ES: permukaan dibuat (OpenGL ES 2.0 langsung)");
#else
            npsx_log("GPU OpenGL ES: permukaan dibuat (QPainter-OpenGL)");
#endif
        }
        m_gl->setGeometry(0, 0, width(), height());
        m_gl->show(); m_gl->raise();
        m_gl->update();
    } else if (m_gl) {
        npsxKillGl(m_gl, false);
    }
#else
    if (m_gpu) { m_gpu = false; m_view = 0; m_gpuErr = "tidak ada di build ini"; }
#endif
}

void EmuWidget::paintScene(QPainter& p, bool gl) {
    const QImage& f = Core::get().frame();
    if (f.isNull()) {
        p.fillRect(rect(), Qt::black);
    } else {
        QRect r = targetRect(f);
        if (r.left() > 0) {
            p.fillRect(0, 0, r.left(), height(), Qt::black);
            p.fillRect(r.right() + 1, 0, width() - r.right() - 1, height(), Qt::black);
        }
        if (r.top() > 0) {
            p.fillRect(0, 0, width(), r.top(), Qt::black);
            p.fillRect(0, r.bottom() + 1, width(), height() - r.bottom() - 1, Qt::black);
        }
        bool smooth = false;
        const QImage* img = filtered(f, r.size(), smooth);
        if (gl) {   // GPU: gambar dikirim sebagai tekstur, GPU yang memperbesar (bilinear bila Filter GPU = Bilinear)
            QImage conv; const QImage* gi = img;
            if (img->format() != QImage::Format_RGB32) { conv = img->convertToFormat(QImage::Format_RGB32); gi = &conv; }   // tekstur selalu RGB32
            if (g_glLog) npsx_log("GL tahap: video %dx%d", gi->width(), gi->height());
            p.setRenderHint(QPainter::SmoothPixmapTransform, smooth || m_glBilinear);
            p.drawImage(r, *gi);
            p.setRenderHint(QPainter::SmoothPixmapTransform, false);
            if (g_glLog) npsx_log("GL tahap: video selesai");
        } else if (img->format() == QImage::Format_RGB16) {
            if (m_noBlend) p.setCompositionMode(QPainter::CompositionMode_Source);   // salin langsung
            p.drawImage(r, *img);
            p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        } else {
            p.setCompositionMode(QPainter::CompositionMode_Source);
            if (smooth) p.setRenderHint(QPainter::SmoothPixmapTransform, true);   // 3x/4x -> ukuran layar
            p.drawImage(r, *img);
            if (smooth) p.setRenderHint(QPainter::SmoothPixmapTransform, false);
            p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        }
    }
    if (gl) {   // jalur QPainter-OpenGL (cadangan bila OpenGL ES 2.0 langsung tidak ada): UI jadi satu gambar
        QImage ov(size(), QImage::Format_ARGB32_Premultiplied);
        ov.fill(0);
        { QPainter q(&ov); paintUi(q); }
        p.drawImage(0, 0, ov);
    } else {
        paintUi(p);
    }
}

quint32 EmuWidget::uiSig() {
    quint32 h = 17;
    for (int i = 0; i < m_btns.size(); ++i) {
        const bool down = (m_btns[i].kind == K_MACRO) && m_macroOn[m_btns[i].id - 100];   // tombol biasa digambar terpisah
        h = h * 31 + (down ? 1 : 0);
    }
    h = h * 31 + (m_macroOn[0] ? 1 : 0) + (m_macroOn[1] ? 2 : 0);
    h = h * 31 + (m_showPad ? 1 : 0) + (m_showFps ? 2 : 0) + m_padMode * 4;
    h = h * 31 + (quint32)qHash(m_fpsText);
    h = h * 31 + (quint32)(m_analog * 4 + m_padOpIdx);
    h = h * 31 + (m_stickMode ? 1 : 0) + (m_swapMode * 2);
    h = h * 31 + (quint32)(m_pmPad.cacheKey() & 0xffff) + (quint32)(m_pmMenu.cacheKey() & 0xffff) + (quint32)(m_dpadBase.cacheKey() & 0xffff);
    h = h * 31 + (quint32)m_pmIdle.size();
    return h;
}

void EmuWidget::paintUi(QPainter& p) {
    if (m_editing) p.fillRect(rect(), QColor(0, 0, 0, 110));

    // Opasitas sudah dihitung di buildPadPixmaps(): di sini cukup drawPixmap biasa.
    if (m_showPad || m_editing) {
        if (!m_dpadBase.isNull()) p.drawPixmap(m_dpadRect.topLeft(), m_dpadBase);
        for (int i = 0; i < m_btns.size() && i < m_pmIdle.size(); ++i) {
            bool down = (m_btns[i].kind == K_MACRO) ? m_macroOn[m_btns[i].id - 100] : (!m_uiLayer && Core::get().pressed(m_btns[i].id));
            p.drawPixmap(m_btns[i].r.topLeft(), down ? m_pmDown[i] : m_pmIdle[i]);
        }
    }

    if (m_showPad || m_editing) paintSticks(p);

    if ((m_padMode != 2 || m_editing) && !m_pmPad.isNull())  p.drawPixmap(padBtnRect().topLeft(),  m_pmPad);
    if ((m_padMode != 2 || m_editing) && !m_pmMenu.isNull()) p.drawPixmap(menuBtnRect().topLeft(), m_pmMenu);

    if (m_showFps && !m_fpsText.isEmpty()) {
        if (m_pmFps.isNull()) {
            QFont f = pxFont(14, true);
            QFontMetrics fm(f);
            QSize sz(fm.width(m_fpsText) + 12, fm.height() + 4);
            m_pmFps = QPixmap(sz); m_pmFps.fill(Qt::transparent);
            QPainter pf(&m_pmFps);
            pf.setRenderHint(QPainter::Antialiasing, true);
            pf.setPen(Qt::NoPen); pf.setBrush(QColor(0, 0, 0, 150));
            pf.drawRoundedRect(QRectF(0, 0, sz.width(), sz.height()), 5, 5);
            pf.setFont(f); pf.setPen(QColor(120, 255, 120));
            pf.drawText(QRect(QPoint(0, 0), sz), Qt::AlignCenter, m_fpsText);
        }
        p.drawPixmap(6, 6, m_pmFps);
    }

    paintOverlay(p);
}

void EmuWidget::paintOverlay(QPainter& p) {
    if (m_showLog) {   // Tampilkan log (diagnostik sentuhan), diatur di menu CPU
        QString dbg = QString("jari:%1 max:%2 tch:%3 mouse:%4 btn:%5 trk:%6")
            .arg(m_dbgPts).arg(m_dbgMaxPts).arg(m_dbgTouchEv).arg(m_dbgMouseEv)
            .arg(QString::number(m_keyMask | m_touchMask, 16)).arg(m_tpts.size());
        int ly0 = 6 + (m_showFps && !m_pmFps.isNull() ? m_pmFps.height() : 0);
        p.setFont(pxFont(12, false));
        p.setPen(Qt::black); p.drawText(7, 7 + ly0 + 14, dbg);
        p.setPen(QColor(255, 255, 120)); p.drawText(6, 6 + ly0 + 13, dbg);
    }

    if (m_editing) {
        for (int g = 0; g < G_COUNT; ++g) {
            if (groupRect(g).isNull()) continue;
            QRect gr = groupRect(g).adjusted(-4, -4, 4, 4);
            p.setPen(QPen(g == m_dragGrp ? QColor(255, 220, 60) : QColor(255, 255, 255, 200), 1.5, Qt::DashLine));
            p.setBrush(g == m_dragGrp ? QBrush(QColor(255, 220, 60, 40)) : QBrush(Qt::NoBrush));
            p.drawRoundedRect(gr, 8, 8);
            if (g == G_DPAD || g == G_ACTION || g == G_MACRO1 || g == G_MACRO2) {
                p.setFont(pxFont(12, true));
                p.setPen(QColor(255, 235, 140));
                p.drawText(gr.adjusted(6, 4, 0, 0), Qt::AlignLeft | Qt::AlignTop, GROUPNAME[g]);
            }
        }
        p.setFont(pxFont(18, true));
        p.setPen(QPen(QColor(255, 255, 255, 220), 1.5));
        p.setBrush(QColor(40, 110, 60, 235));
        p.drawRoundedRect(editDoneRect(), 10, 10);
        p.setPen(Qt::white); p.drawText(editDoneRect(), Qt::AlignCenter, "Selesai");
        p.setPen(QPen(QColor(255, 255, 255, 220), 1.5));
        p.setBrush(QColor(120, 70, 40, 235));
        p.drawRoundedRect(editResetRect(), 10, 10);
        p.setPen(Qt::white); p.drawText(editResetRect(), Qt::AlignCenter, "Reset");
        {
            QFont fi = pxFont(15, false);
            QFontMetrics im(fi);
            QString tip = "Seret tombol ke posisi yang diinginkan";
            int tw = im.width(tip) + 28;
            QRect tr((width() - tw) / 2, height() / 2 - 21 - 38, tw, 28);
            p.setFont(fi);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0, 0, 0, 190));
            p.drawRoundedRect(tr, 8, 8);
            p.setPen(Qt::white);
            p.drawText(tr, Qt::AlignCenter, tip);
        }
    }

    if (m_menuOpen && !m_items.isEmpty()) {
        p.fillRect(rect(), QColor(0, 0, 0, 170));
        QRect panel = m_items.first().r.united(m_items.last().r).adjusted(-8, -34, 8, 10);
        p.setPen(QColor(120, 120, 130));
        p.setBrush(QColor(28, 30, 38));
        p.drawRoundedRect(panel, 10, 10);
        p.setFont(pxFont(19, true));
        p.setPen(QColor(200, 210, 255));
        p.drawText(QRect(panel.left(), panel.top() + 2, panel.width(), 30), Qt::AlignCenter, pageTitle());
        QFont fm = pxFont(20, true);
        QFontMetrics fmt(fm);
        p.setFont(fm);
        for (int i = 0; i < m_items.size(); ++i) {
            const Item& it = m_items[i];
            bool sel = (i == m_sel);
            bool waiting = (it.id >= MI_KEY0 && it.id - MI_KEY0 == m_waitAct);
            p.setPen(sel ? QColor(255, 255, 255) : QColor(70, 72, 84));
            p.setBrush(waiting ? QColor(150, 90, 40) : (sel ? QColor(60, 90, 170) : QColor(44, 46, 58)));
            p.drawRoundedRect(it.r, 8, 8);
            p.setPen(itemDim(it.id) ? QColor(120, 122, 134) : QColor(Qt::white));   // abu-abu = tidak berlaku
            QRect tr = it.r.adjusted(12, 0, -8, 0);
            p.drawText(tr, Qt::AlignVCenter | Qt::AlignLeft, fmt.elidedText(itemText(it.id), Qt::ElideRight, tr.width()));
        }

        QString note = m_msg;
        bool isMsg = !note.isEmpty();
        if (!isMsg) {
            if (m_waitAct >= 0) note = QString("Tekan tombol untuk ") + ACTS[m_waitAct].name + " (ketuk layar = batal)";
            else if (m_page == 7) {
                int cid = (m_sel >= 0 && m_sel < m_items.size()) ? m_items[m_sel].id : -1;
                if (cid == MI_ASPECT || cid == MI_INTSCALE) note = "Tidak berlaku di Native; Integer mengabaikan Aspect";
                else if (cid == MI_DITHER) note = "True Color = tanpa pola titik. PS1 Asli = dither konsol";
                else if (cid == MI_DEINT) note = "Hanya terlihat pada gambar 480 baris (interlace)";
            }
            else if (m_page == 1) {
                int cid = (m_sel >= 0 && m_sel < m_items.size()) ? m_items[m_sel].id : -1;
                note = (cid == MI_FILTER) ? "Kiri/kanan atau ketuk sisi kiri = sebelumnya. Berat: HQ, xBRZ, SAI"
                                          : (cid == MI_FPSLOCK) ? "Hemat CPU di 60/30/20/15/10; lainnya hanya batasi tampilan"
                                          : "*berlaku saat game dimuat ulang";
            }
            else if (m_page == 6) {
                int cid = (m_sel >= 0 && m_sel < m_items.size()) ? m_items[m_sel].id : -1;
                if (cid == MI_GLF) note = "Berlaku di Video > Tampilan: OpenGL ES";
                else if (cid == MI_SCANLVL) note = scanLvlOn() ? "Kiri/kanan: 1 (tipis) - 5 (gelap)" : "Aktif bila Tampilan = OpenGL ES dan Filter GPU = Scanlines";
                else if (cid == MI_VSYNC) note = "Berlaku di OpenGL ES. OFF = lebih lancar, bisa ada tearing";
            }
            else if (m_page == 4) note = "Pilih aksi, lalu tekan tombol fisik";
            else if (m_page == 5) note = "Tombol layar: ketuk untuk mengubah";
        }
        if (!note.isEmpty()) {
            QFont fn = pxFont(17, isMsg);
            QFontMetrics nm(fn);
            QString t = nm.elidedText(note, Qt::ElideRight, width() - 56);
            int tw = nm.width(t) + 32;
            QRect nr((width() - tw) / 2, height() - 42, tw, 32);
            p.setFont(fn);
            p.setPen(QPen(QColor(255, 255, 255, 210), 1.5));
            p.setBrush(isMsg ? QColor(36, 110, 62, 245) : QColor(20, 22, 30, 240));
            p.drawRoundedRect(nr, 9, 9);
            p.setPen(Qt::white);
            p.drawText(nr, Qt::AlignCenter, t);
        }
    }
}

void EmuWidget::nativeKey(int type, int scan, int repeats) {
    static int n = 0;
    if (n >= 120) return;
    ++n;
    npsx_log("RAWKEY type=%d scan=0x%x rep=%d jariAktif=%d", type, scan, repeats, s_inst ? s_inst->m_nat.size() : -1);
}

void EmuWidget::nativePointer(int num, int kind, int x, int y) {
    if (s_inst) s_inst->onNativePointer(num, kind, QPoint(x, y));
}

void EmuWidget::onNativePointer(int num, int kind, const QPoint& winPos) {
    if (!isVisible()) { m_nat.clear(); return; }
    if (m_nativeLog < 80) { ++m_nativeLog; npsx_log("NATIVE num=%d kind=%d x=%d y=%d", num, kind, winPos.x(), winPos.y()); }
    m_nativeSeen = true;
    if (m_touchSeen) { m_nat.clear(); return; }   // jalur Qt (QTouchEvent) sudah jalan: itu satu-satunya sumber jari
    if (m_menuOpen || m_editing) { m_nat.clear(); return; }   // menu & editor tetap lewat event mouse
    QPoint pos = mapFrom(window(), winPos);
    if (kind == 2) m_nat.remove(num); else m_nat[num] = pos;
    applyTouch(m_nat.values());
}

// Jari yang dipakai analog dikeluarkan dari daftar supaya tidak ikut menekan tombol.
// Jari yang sudah memegang stik boleh keluar lingkaran (sampai 2,5x jari-jari).
void EmuWidget::updateSticks(QList<QPoint>& pts) {
    for (int i = 0; i < 2; ++i) {
        const QRect r = m_stickRect[i];
        int best = -1, bx = 0, by = 0;
        if (!r.isNull()) {
            const QPoint c = r.center(), ref = m_stickHeld[i] ? m_stickPt[i] : c;
            const double rad = r.width() / 2.0, lim = m_stickHeld[i] ? rad * 2.5 : rad * 1.1;
            double bd = 1e18;
            for (int k = 0; k < pts.size(); ++k) {
                const double ox = pts[k].x() - c.x(), oy = pts[k].y() - c.y();
                const double rx = pts[k].x() - ref.x(), ry = pts[k].y() - ref.y();
                if (ox * ox + oy * oy <= lim * lim && rx * rx + ry * ry < bd) { bd = rx * rx + ry * ry; best = k; }
            }
            if (best >= 0) {
                double x = (pts[best].x() - c.x()) / (rad * 0.8), y = (pts[best].y() - c.y()) / (rad * 0.8);
                const double len = qSqrt(x * x + y * y);
                if (len > 1.0) { x /= len; y /= len; }
                if (len < 0.15) { x = 0; y = 0; }                  // zona mati
                bx = (int)(x * 32767); by = (int)(y * 32767);
                m_stickPt[i] = pts[best];
                pts.removeAt(best);
            }
        }
        m_stickHeld[i] = (best >= 0);
        Core::get().setStick(i, bx, by);
    }
}

QRect EmuWidget::knobRect(int i) const {
    const QRect r = m_stickRect[i];
    const qreal rad = r.width() / 2.0, k = rad * 0.45;
    QPointF c = QRectF(r).center();
    if (m_stickHeld[i]) {
        QPointF d = QPointF(m_stickPt[i]) - c;
        const qreal len = qSqrt(d.x() * d.x() + d.y() * d.y()), mx = rad - k;
        if (len > mx && len > 0) d *= mx / len;
        c += d;
    }
    return QRect(qRound(c.x() - k), qRound(c.y() - k), qRound(2 * k), qRound(2 * k));
}

void EmuWidget::dynSprites(QList<QPair<QPixmap, QPoint> >& out) const {
    if (!m_showPad) return;
    for (int i = 0; i < m_btns.size() && i < m_pmDown.size(); ++i)
        if (m_btns[i].id < 16 && Core::get().pressed(m_btns[i].id)) out << qMakePair(m_pmDown[i], m_btns[i].r.topLeft());
    for (int i = 0; i < 2; ++i)
        if (!m_stickRect[i].isNull()) out << qMakePair(m_pmKnob[i], knobRect(i).topLeft());
}

// Alas stik ikut lapisan tetap; kenopnya gambar kecil siap pakai (dipindah saja, tidak digambar ulang).
void EmuWidget::paintSticks(QPainter& p) {
    const qreal op = m_editing ? 0.9 : PADOP[m_padOpIdx];
    for (int i = 0; i < 2; ++i) {
        const QRect r = m_stickRect[i];
        if (r.isNull()) continue;
        p.save();
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setOpacity(op);
        p.setPen(QPen(QColor(255, 255, 255), 2));
        p.setBrush(QColor(20, 20, 20, 140));
        p.drawEllipse(r);
        p.restore();
        if (!m_uiLayer) p.drawPixmap(knobRect(i).topLeft(), m_pmKnob[i]);
    }
}

void EmuWidget::applyTouch(const QList<QPoint>& all) {
    if (!m_showPad) return;
    QList<QPoint> pts = all;
    updateSticks(pts);

    bool dir[4] = { false, false, false, false };
    QRect dr = m_dpadRect.isNull() ? QRect() : m_dpadRect.adjusted(-6, -6, 6, 6);
    QPoint c = m_dpadRect.center();
    int dead = m_dpadRect.width() / 3 * 3 / 10;
    foreach (const QPoint& pt, pts) {
        if (!dr.contains(pt)) continue;
        int dx = pt.x() - c.x(), dy = pt.y() - c.y();
        if (dx * dx + dy * dy < dead * dead) continue;
        int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
        if (ax * 1000 >= ay * 414) dir[dx < 0 ? 0 : 1] = true;
        if (ay * 1000 >= ax * 414) dir[dy < 0 ? 2 : 3] = true;
    }
    quint32 tm = 0;
    if (dir[0]) tm |= 1u << RETRO_DEVICE_ID_JOYPAD_LEFT;
    if (dir[1]) tm |= 1u << RETRO_DEVICE_ID_JOYPAD_RIGHT;
    if (dir[2]) tm |= 1u << RETRO_DEVICE_ID_JOYPAD_UP;
    if (dir[3]) tm |= 1u << RETRO_DEVICE_ID_JOYPAD_DOWN;

    foreach (const Btn& b, m_btns) {
        if (b.kind == K_DPAD || b.id >= 16) continue;
        foreach (const QPoint& pt, pts)
            if (b.r.adjusted(-6, -6, 6, 6).contains(pt)) { tm |= 1u << b.id; break; }
    }
    // Tombol makro: toggle sekali per sentuhan (saat jari baru menyentuh), bukan selama disentuh.
    for (int i = 0; i < 2; ++i) {
        bool now = false;
        foreach (const Btn& b, m_btns) {
            if (b.kind != K_MACRO || b.id != 100 + i) continue;
            foreach (const QPoint& pt, pts)
                if (b.r.adjusted(-6, -6, 6, 6).contains(pt)) { now = true; break; }
        }
        if (now && !m_macroHeld[i]) m_macroOn[i] = !m_macroOn[i];
        m_macroHeld[i] = now;
    }
    m_touchMask = tm;
    bool sw = false;                                       // tombol beralih: sekali per sentuhan
    foreach (const Btn& b, m_btns) {
        if (b.id != 102) continue;
        foreach (const QPoint& pt, pts)
            if (b.r.adjusted(-6, -6, 6, 6).contains(pt)) { sw = true; break; }
    }
    const bool flip = sw && !m_swapHeld;
    m_swapHeld = sw;
    if (flip) {
        m_stickMode = !m_stickMode;
        m_stickHeld[0] = false; Core::get().setStick(0, 0, 0);
        layoutButtons(); buildPadPixmaps();
    }
    pushButtons();
}

bool EmuWidget::event(QEvent* e) {
    QEvent::Type t = e->type();

    if (m_editing) {
        if (t == QEvent::MouseButtonPress || t == QEvent::MouseMove || t == QEvent::MouseButtonRelease) {
            QMouseEvent* me = static_cast<QMouseEvent*>(e);
            if (t == QEvent::MouseButtonPress) editPress(me->pos());
            else if (t == QEvent::MouseMove) editMove(me->pos());
            else editRelease();
            return true;
        }
        if (t == QEvent::TouchBegin || t == QEvent::TouchUpdate || t == QEvent::TouchEnd) {
            m_touchSeen = true;
            QTouchEvent* te = static_cast<QTouchEvent*>(e);
            if (!te->touchPoints().isEmpty()) {
                QPoint pos = te->touchPoints().first().pos().toPoint();
                if (t == QEvent::TouchBegin) editPress(pos);
                else if (t == QEvent::TouchUpdate) editMove(pos);
            }
            if (t == QEvent::TouchEnd) editRelease();
            return true;
        }
    }

    if (t == QEvent::MouseButtonPress || t == QEvent::MouseMove || t == QEvent::MouseButtonRelease) {
        QMouseEvent* me = static_cast<QMouseEvent*>(e);
        ++m_dbgMouseEv;
        if (m_dbgMouseEv <= 30) npsx_log("MOUSE type=%d touchSeen=%d", (int)t, (int)m_touchSeen);
        if (m_menuOpen) {
            if (t == QEvent::MouseButtonPress) menuTap(me->pos());
            return true;
        }
        if (t == QEvent::MouseButtonPress && hitUtility(me->pos())) return true;
        if (!m_touchSeen && !m_nativeSeen) {
            QList<QPoint> pts;
            if (t != QEvent::MouseButtonRelease) pts << me->pos();
            applyTouch(pts);
            return true;
        }
    }

    if (t == QEvent::TouchBegin || t == QEvent::TouchUpdate || t == QEvent::TouchEnd) {
        m_touchSeen = true;
        QTouchEvent* te = static_cast<QTouchEvent*>(e);
        ++m_dbgTouchEv;
        logTouch(t, te);
        m_dbgPts = te->touchPoints().size();
        if (m_dbgPts > m_dbgMaxPts) m_dbgMaxPts = m_dbgPts;
        if (m_menuOpen) {
            if (t == QEvent::TouchBegin && !te->touchPoints().isEmpty())
                menuTap(te->touchPoints().first().pos().toPoint());
            return true;
        }
        if (t == QEvent::TouchBegin && !te->touchPoints().isEmpty() &&
            hitUtility(te->touchPoints().first().pos().toPoint())) return true;
        // Daftar jari dikelola sendiri per id: tidak bergantung pada apakah sistem melaporkan
        // semua jari atau hanya jari yang berubah. TouchBegin/TouchEnd selalu mereset daftar,
        // sehingga tombol tidak bisa "nyangkut" kalau satu kejadian lepas hilang.
        // QTouchEvent memuat SEMUA jari yang aktif, jadi daftar dibangun ulang setiap event:
        // tidak ada jari yang bisa "nyangkut" kalau satu kejadian lepas hilang.
        const qint64 nowMs = m_clock.elapsed();
        if (t == QEvent::TouchBegin || t == QEvent::TouchEnd) { m_tpts.clear(); m_relPts.clear(); }
        if (t == QEvent::TouchEnd) {
            m_nat.clear();
            applyTouch(QList<QPoint>());          // semua jari lepas: langsung bersih
        } else {
            m_tpts.clear();
            foreach (const QTouchEvent::TouchPoint& tp, te->touchPoints()) {
                if (tp.state() == Qt::TouchPointReleased) {
                    if (te->touchPoints().size() > 1)
                        m_relPts.append(qMakePair(tp.pos().toPoint(), nowMs + 60));
                } else m_tpts[tp.id()] = tp.pos().toPoint();
            }
            refreshTouch();
        }
        return true;
    }
    if (t == QEvent::Show) { window()->activateWindow(); setFocus(Qt::ActiveWindowFocusReason); }
    if (t == QEvent::Resize) {
        layoutButtons(); buildPadPixmaps(); layoutMenu();
#ifdef NPSX_GL
        if (m_gl) m_gl->setGeometry(0, 0, width(), height());
#endif
    }
    return QWidget::event(e);
}

void EmuWidget::stepFpsLock(int dir) {
    int i = m_fpsLock / 5;                                   // 0 = OFF, 2..12 = 10..60 FPS (1 tidak dipakai)
    i += (dir < 0 ? -1 : 1);
    if (i == 1) i = (dir < 0 ? 0 : 2);
    if (i > 12) i = 0;
    if (i < 0) i = 12;
    m_fpsLock = i * 5;
    m_nextDraw = 0.0;
}

bool EmuWidget::itemDim(int id) const {
    if (id == MI_SCANLVL) return !scanLvlOn();
    if (id == MI_INTSCALE) return m_view == 3;
    if (id == MI_ASPECT) return m_view == 3 || m_intScale;
    if (id == MI_CDTURBO) return !Core::get().queried("pcsx_rearmed_cd_turbo");
    if (id == MI_ASKIP || id == MI_SKIP) return m_fpsLock > 0;   // frameskip diabaikan selama Kunci FPS aktif
    return false;
}

void EmuWidget::stepGlFilter(int dir) {
    m_glFilter = (m_glFilter + (dir < 0 ? 4 : 1)) % 5;   // Bilinear, Nearest, Scanlines, Sharp Bilinear, CRT
    m_glBilinear = (m_glFilter == 0);
}

void EmuWidget::navStep(int k) {
    int n = m_items.size();
    if (n <= 0) return;
    int id = (m_sel >= 0 && m_sel < n) ? m_items[m_sel].id : -1;
    if (k == Qt::Key_Up)        m_sel = (m_sel + n - 1) % n;
    else if (k == Qt::Key_Down) m_sel = (m_sel + 1) % n;
    else if (k == Qt::Key_Left || k == Qt::Key_Right) {
        if (m_page == 4) {
            int rows = (n + 1) / 2;
            m_sel = (m_sel + rows) % (rows * 2);
            if (m_sel >= n) m_sel = n - 1;
        } else if (id == MI_VOL) {
            m_vol = stepVol(m_vol, k == Qt::Key_Right ? 1 : -1);
            applySettings(); saveSettings();
        } else if (id == MI_VOLP) {            // kiri/kanan: Kecil 10% - Sedang 25% - Tinggi 50%
            if (k == Qt::Key_Right) m_vol = m_vol < 10 ? 10 : m_vol < 25 ? 25 : 50;
            else                    m_vol = m_vol > 50 ? 50 : m_vol > 25 ? 25 : 10;
            applySettings(); saveSettings();
        } else if (id == MI_STRETCH) {          // kiri/kanan: ON <-> OFF
            m_stretch = !m_stretch;
            applySettings(); saveSettings();
        } else if (id == MI_GLF) {
            stepGlFilter(k == Qt::Key_Right ? 1 : -1);
            applySettings(); saveSettings();
        } else if (id == MI_FPSLOCK) {
            stepFpsLock(k == Qt::Key_Right ? 1 : -1);
            applySettings(); saveSettings();
        } else if (id == MI_ASPECT) {
            m_aspect = (m_aspect + (k == Qt::Key_Right ? 1 : 2)) % 3;
            applySettings(); saveSettings();
        } else if (id == MI_INTSCALE) {
            m_intScale = !m_intScale;
            applySettings(); saveSettings();
        } else if (id == MI_CDTURBO) {
            if (Core::get().queried("pcsx_rearmed_cd_turbo")) m_cdTurbo = !m_cdTurbo;
            applySettings(); saveSettings();
        } else if (id == MI_DITHER) {
            m_dither ^= 1;
            applySettings(); saveSettings();
        } else if (id == MI_DEINT) {
            m_deint = (m_deint + (k == Qt::Key_Right ? 1 : 3)) % 4;
            applySettings(); saveSettings();
        } else if (id == MI_SCANLVL) {
            if (!scanLvlOn()) m_msg = "Aktif bila Tampilan = OpenGL ES dan Filter GPU = Scanlines";
            else { m_msg.clear(); m_glScanLvl += (k == Qt::Key_Right ? 1 : -1); if (m_glScanLvl > 5) m_glScanLvl = 1; if (m_glScanLvl < 1) m_glScanLvl = 5; }
            applySettings(); saveSettings();
        } else if (id == MI_VSYNC) {
            m_vsync = !m_vsync;
            applySettings(); saveSettings();
        } else if (id == MI_CLOCK) {
            Core::get().setCpuClock(stepCpuClock(Core::get().cpuClock(), k == Qt::Key_Right ? 1 : -1));
            applySettings(); saveSettings();
        } else if (id == MI_SWAP) {
            m_swapMode = (m_swapMode + (k == Qt::Key_Right ? 1 : 2)) % 3; m_stickMode = (m_swapMode == 1);
            releaseAll(); layoutButtons(); buildPadPixmaps(); applySettings(); saveSettings();
        } else if (id == MI_ANALOG) {
            m_analog = (m_analog + (k == Qt::Key_Right ? 1 : 3)) % 4;
            releaseAll(); layoutButtons(); buildPadPixmaps(); applySettings(); saveSettings();
        } else if (id == MI_MACRO1 || id == MI_MACRO2) {
            stepMacro(id == MI_MACRO1 ? 0 : 1, k == Qt::Key_Right ? 1 : -1);
            layoutButtons(); buildPadPixmaps(); saveSettings();
        } else if (id == MI_FILTER) {
            stepFilter(k == Qt::Key_Right ? 1 : -1);
            applySettings(); saveSettings();
        }
    }
    refresh();
}

void EmuWidget::navTick() {
    int n = m_items.size();
    if (!m_menuOpen || m_editing || m_waitAct >= 0 || m_navKey == 0 || n <= 0) {
        m_navT.stop(); m_navKey = 0; return;
    }
    bool horiz = (m_navKey == Qt::Key_Left || m_navKey == Qt::Key_Right);
    int id = (m_sel >= 0 && m_sel < n) ? m_items[m_sel].id : -1;
    if (horiz && !(m_page != 4 && (id == MI_VOL || id == MI_CLOCK))) { m_navT.stop(); m_navKey = 0; return; }
    m_navT.setInterval(55);
    navStep(m_navKey);
}

void EmuWidget::keyPressEvent(QKeyEvent* e) {
    int k = e->key();
    { static int kn = 0; if (kn < 120) { ++kn; npsx_log("QTKEY press key=0x%x rep=%d jariAktif=%d", k, (int)e->isAutoRepeat(), m_nat.size()); } }
    bool reserved = (k == Qt::Key_Backspace || k == Qt::Key_Escape || k == Qt::Key_Menu);

    if (m_editing) {
        if (reserved && !e->isAutoRepeat()) endEdit();
        return;
    }

    if (m_menuOpen) {
        if (e->isAutoRepeat()) return;
        if (m_waitAct >= 0) {
            if (reserved) { m_waitAct = -1; m_msg = "Dibatalkan"; }
            else if (k > 0) {
                int a = m_waitAct;
                bindKey(a, k);
                m_waitAct = -1;
                m_msg = QString(ACTS[a].name) + " = " + keyName(k);
            }
            refresh();
            return;
        }
        if (k == Qt::Key_Up || k == Qt::Key_Down || k == Qt::Key_Left || k == Qt::Key_Right) {
            navStep(k);
            m_navKey = k;
            m_navT.start(320);
            return;
        }
        int n = m_items.size();
        int id = (m_sel >= 0 && m_sel < n) ? m_items[m_sel].id : -1;
        if (false) {}
        else if (k == Qt::Key_Return || k == Qt::Key_Enter || k == Qt::Key_Select) { if (id >= 0) activate(id); }
        else if (reserved) { if (m_page != 0) backPage(); else closeMenu(); }
        refresh();
        return;
    }

    if (reserved) { openMenu(); return; }
    unsigned id = keyToId(k);
    if (id < 16) { if (!e->isAutoRepeat()) { m_keyMask |= 1u << id; pushButtons(); } return; }
    if (k == Qt::Key_Tab || k == Qt::Key_H) togglePad();
}

void EmuWidget::keyReleaseEvent(QKeyEvent* e) {
    if (m_navKey && e->key() == m_navKey && !e->isAutoRepeat()) { m_navT.stop(); m_navKey = 0; }
    unsigned id = keyToId(e->key());
    if (id < 16 && !e->isAutoRepeat()) { m_keyMask &= ~(1u << id); pushButtons(); }
}
