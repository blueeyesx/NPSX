#include "core.h"
#include <QFile>
#include <QDir>
#include <QFileInfo>
#include <string.h>
#include <QAudioOutput>
#include <QAudioFormat>
#include <stdio.h>
#include <stdarg.h>
#include <QIODevice>
// Log ke E:\PS1\npsx.log (di-flush tiap baris, supaya tetap ada walau aplikasi crash)
static FILE* g_log = 0;
static void logOpen() { if (g_log) fclose(g_log); g_log = fopen("E:/PS1/npsx.log", "w"); }
static void logPrint(const char* fmt, ...) {
    if (!g_log) return;
    va_list ap; va_start(ap, fmt); vfprintf(g_log, fmt, ap); va_end(ap);
    fputc('\n', g_log); fflush(g_log);
}
static void RETRO_CALLCONV coreLogCb(enum retro_log_level, const char* fmt, ...) {
    if (!g_log) return;
    va_list ap; va_start(ap, fmt); vfprintf(g_log, fmt, ap); va_end(ap);
    fflush(g_log);
}
static QAudioOutput* g_ao = 0; static QIODevice* g_aio = 0;

extern "C" {
void retro_set_environment(retro_environment_t);
void retro_set_video_refresh(retro_video_refresh_t);
void retro_set_audio_sample(retro_audio_sample_t);
void retro_set_audio_sample_batch(retro_audio_sample_batch_t);
void retro_set_input_poll(retro_input_poll_t);
void retro_set_input_state(retro_input_state_t);
void retro_init(void); void retro_deinit(void);
bool retro_load_game(const struct retro_game_info*);
void retro_unload_game(void); void retro_run(void);
void retro_get_system_av_info(struct retro_system_av_info*);
void retro_set_controller_port_device(unsigned, unsigned);
size_t retro_serialize_size(void);
bool retro_serialize(void*, size_t);
bool retro_unserialize(const void*, size_t);
}

static void defVar(QMap<QByteArray,QByteArray>& m, const char* k, const char* v) {
    if (!m.contains(QByteArray(k))) m[QByteArray(k)] = QByteArray(v);
}

Core& Core::get() { static Core c; return c; }

bool Core::envCb(unsigned cmd, void* data) {
    Core& c = get();
    switch (cmd) {
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
        c.m_fmt = *(int*)data; return true;
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
        *(const char**)data = c.m_sys.constData(); return true;
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
        *(const char**)data = c.m_save.constData(); return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
        retro_variable* v = (retro_variable*)data;
        QMap<QByteArray,QByteArray>::iterator it = c.m_vars.find(v->key);
        if (it == c.m_vars.end()) return false;
        v->value = it.value().constData(); return true; }
#ifdef RETRO_ENVIRONMENT_SET_AUDIO_BUFFER_STATUS_CALLBACK
    case RETRO_ENVIRONMENT_SET_AUDIO_BUFFER_STATUS_CALLBACK: {
        const struct retro_audio_buffer_status_callback* cb = (const struct retro_audio_buffer_status_callback*)data;
        c.m_absCb = cb ? cb->callback : 0; return true; }
#endif
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
        ((struct retro_log_callback*)data)->log = coreLogCb; return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
        *(bool*)data = c.m_dirty; c.m_dirty = false; return true;
    case RETRO_ENVIRONMENT_SET_VARIABLES:
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2:
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2_INTL:
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_INTL:
    case RETRO_ENVIRONMENT_SET_CONTROLLER_INFO:
    case RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS:
        return true;
    default: return false;
    }
}

void Core::videoCb(const void* d, unsigned w, unsigned h, size_t pitch) {
    if (!d) return;                                   // frame di-skip oleh core
    Core& c = get();
    if (c.m_fmt != RETRO_PIXEL_FORMAT_XRGB8888 && c.m_rgb16 && !c.m_raw) {
        // Fast 2x integer scaling (320x240 -> 640x480) agar Qt menggambar 1:1 tanpa stretch-blitter
        const unsigned scale2x = (w <= 320 && h <= 240) ? 2 : 1;
        const unsigned dw = w * scale2x, dh = h * scale2x;
        if (c.m_frame.width() != (int)dw || c.m_frame.height() != (int)dh || c.m_frame.format() != QImage::Format_RGB16)
            c.m_frame = QImage(dw, dh, QImage::Format_RGB16);
        if (scale2x == 2) {
            const size_t dstStride = (size_t)dw * 2;
            for (unsigned y = 0; y < h; y++) {
                const quint16* src = (const quint16*)((const char*)d + y * pitch);
                quint32* dst0 = (quint32*)c.m_frame.scanLine(y * 2);
                for (unsigned x = 0; x < w; x++) {
                    quint32 px = src[x];
                    dst0[x] = px | (px << 16);
                }
                memcpy(c.m_frame.scanLine(y * 2 + 1), dst0, dstStride);
            }
        } else {
            const size_t rowBytes = (size_t)w * 2;
            if (pitch == rowBytes && (size_t)c.m_frame.bytesPerLine() == rowBytes) {
                memcpy(c.m_frame.bits(), d, rowBytes * h);
            } else {
                const char* src = (const char*)d;
                for (unsigned y = 0; y < h; y++)
                    memcpy(c.m_frame.scanLine(y), src + y * pitch, rowBytes);
            }
        }
        c.m_frames++;
        return;
    }

    if (c.m_frame.width() != (int)w || c.m_frame.height() != (int)h || c.m_frame.format() != QImage::Format_RGB32)
        c.m_frame = QImage(w, h, QImage::Format_RGB32);   // RGB32: jalur skala tercepat di Qt
    if (c.m_fmt == RETRO_PIXEL_FORMAT_XRGB8888) {
        for (unsigned y = 0; y < h; y++) {
            quint32* dst = (quint32*)c.m_frame.scanLine(y);
            const quint32* src = (const quint32*)((const char*)d + y * pitch);
            for (unsigned x = 0; x < w; x++) dst[x] = src[x] | 0xFF000000u;
        }
    } else {
        for (unsigned y = 0; y < h; y++) {
            quint32* dst = (quint32*)c.m_frame.scanLine(y);
            const quint16* src = (const quint16*)((const char*)d + y * pitch);
            unsigned x = 0;
            // Baca 2 piksel sekaligus (32-bit word load) bila alamat sejajar 4-byte agar bus ARM11 lebih ringan
            if ((((quintptr)src) & 3) == 0) {
                const quint32* src32 = (const quint32*)src;
                unsigned pairs = w >> 1;
                for (unsigned i = 0; i < pairs; i++) {
                    quint32 pair = src32[i];
                    quint32 a = pair & 0xFFFFu;
                    quint32 b = pair >> 16;
                    quint32 xa = ((a & 0xF800u) << 8) | ((a & 0x07E0u) << 5) | ((a & 0x001Fu) << 3);
                    quint32 xb = ((b & 0xF800u) << 8) | ((b & 0x07E0u) << 5) | ((b & 0x001Fu) << 3);
                    dst[x]     = 0xFF000000u | xa | ((xa >> 5) & 0x070007u) | ((xa >> 6) & 0x000300u);
                    dst[x + 1] = 0xFF000000u | xb | ((xb >> 5) & 0x070007u) | ((xb >> 6) & 0x000300u);
                    x += 2;
                }
            } else {
                for (; x + 1 < w; x += 2) {
                    quint32 a = src[x], b = src[x + 1];
                    quint32 xa = ((a & 0xF800u) << 8) | ((a & 0x07E0u) << 5) | ((a & 0x001Fu) << 3);
                    quint32 xb = ((b & 0xF800u) << 8) | ((b & 0x07E0u) << 5) | ((b & 0x001Fu) << 3);
                    dst[x]     = 0xFF000000u | xa | ((xa >> 5) & 0x070007u) | ((xa >> 6) & 0x000300u);
                    dst[x + 1] = 0xFF000000u | xb | ((xb >> 5) & 0x070007u) | ((xb >> 6) & 0x000300u);
                }
            }
            if (x < w) {
                quint32 a = src[x];
                quint32 xa = ((a & 0xF800u) << 8) | ((a & 0x07E0u) << 5) | ((a & 0x001Fu) << 3);
                dst[x] = 0xFF000000u | xa | ((xa >> 5) & 0x070007u) | ((xa >> 6) & 0x000300u);
            }
        }
    }
    c.m_frames++;
}

void Core::audioCb(int16_t, int16_t) {}
// Limiter halus: di bawah ambang suara diteruskan apa adanya, puncak di atasnya ditekan
// bertahap (tidak dipotong mentah) sehingga penguatan >100% tidak pecah.
static inline int16_t softClip(int x) {
    const int T = 24576, R = 32767 - T;
    if (x > T)       x = T + (int)(((qint64)(x - T) * R) / (x - T + R));
    else if (x < -T) x = -T - (int)(((qint64)(-x - T) * R) / (-x - T + R));
    return (int16_t)x;
}

// Kirim antrean ke perangkat sebanyak yang muat; sisanya disimpan (tidak dibuang).
static void drainAudio(QByteArray& q) {
    if (!g_aio || !g_ao || q.isEmpty()) return;
    int n = qMin(g_ao->bytesFree(), q.size()) & ~3;   // kelipatan 1 frame stereo
    if (n <= 0) return;
    qint64 w = g_aio->write(q.constData(), n);
    if (w > 0) q.remove(0, (int)w);
}

size_t Core::audioBatchCb(const int16_t* d, size_t frames) {
    Core& c = get();
    if (!g_aio) return frames;
    const int samples = (int)frames * 2;
    const int old = c.m_abuf.size();
    c.m_abuf.resize(old + samples * 2);
    int16_t* o = (int16_t*)(c.m_abuf.data() + old);
    const int v = c.m_vol * 256 / 100;
    if (v == 256)     memcpy(o, d, samples * 2);
    else if (v < 256) for (int i = 0; i < samples; i++) o[i] = (int16_t)((d[i] * v) >> 8);
    else              for (int i = 0; i < samples; i++) o[i] = softClip((d[i] * v) >> 8);
    const int KMax = 16384;                        // batas antrean (~93 ms) agar suara tidak telat
    if (c.m_abuf.size() > KMax) c.m_abuf.remove(0, (c.m_abuf.size() - KMax) & ~3);
    drainAudio(c.m_abuf);
    return frames;
}
void Core::pollCb() {}
int16_t Core::inputCb(unsigned port, unsigned dev, unsigned, unsigned id) {
    if (port != 0 || dev != RETRO_DEVICE_JOYPAD || id > 15) return 0;
    return get().m_pad[id];
}

extern "C" int npsx_jit_available(unsigned size);

QString Core::guardPath() const { return QString::fromLocal8Bit(m_save.constData()) + "/npsx_drc.guard"; }

bool Core::dynarecSupported() const {
    static int ok = -1;                                   // 0x410000 >= ukuran ndrc_mem (4 MB + trampolin)
    if (ok < 0) ok = npsx_jit_available(0x410000) ? 1 : 0;
    return ok == 1;
}

void Core::setDynarec(bool on) {
    m_dynarec = on;
    bool useDrc = on && dynarecSupported();
    if (m_running) {                                   // diaktifkan saat game berjalan: pasang guard juga
        if (useDrc && !m_drcGuard) {
            QFile g(guardPath()); if (g.open(QIODevice::WriteOnly)) { g.write("1"); g.close(); }
            m_drcGuard = true; m_okFrames = 0; logPrint("dynarec dinyalakan saat game berjalan");
        } else if (!useDrc && m_drcGuard) { QFile::remove(guardPath()); m_drcGuard = false; }
    }
    setVar("pcsx_rearmed_drc", useDrc ? "enabled" : "disabled");
}

bool Core::load(const QString& iso, const QString& sys, const QString& save) {
    Core& c = *this;
    c.m_sys = sys.toLocal8Bit(); c.m_save = save.toLocal8Bit();
    c.m_stateName = QFileInfo(iso).completeBaseName(); c.m_absCb = 0; c.m_frames = 0;
    c.m_frame = QImage();
    // Nokia E6 Symbian Anna (ARM11, dynarec ari64 bila tersedia): optimasi beban CPU & GPU Unai
    logOpen();
    logPrint("NPSX load: %s", iso.toLocal8Bit().constData());
    QDir().mkpath(QString::fromLocal8Bit(c.m_save.constData()));
    if (QFile::exists(c.guardPath())) {              // sesi sebelumnya crash saat dynarec aktif
        QFile::remove(c.guardPath());
        c.m_dynarec = false; c.m_drcCrashed = true;
        logPrint("Crash dynarec terdeteksi pada sesi sebelumnya -> dynarec dimatikan");
    }
    bool useDrc = c.m_dynarec && c.dynarecSupported();
    logPrint("dynarec: setting=%d supported=%d -> %s", (int)c.m_dynarec, (int)c.dynarecSupported(), useDrc ? "ON" : "OFF");
    c.m_drcGuard = useDrc; c.m_okFrames = 0;
    if (useDrc) { QFile g(c.guardPath()); if (g.open(QIODevice::WriteOnly)) { g.write("1"); g.close(); } }
    c.m_vars["pcsx_rearmed_drc"] = useDrc ? "enabled" : "disabled";
    c.m_vars["pcsx_rearmed_drc_thread"] = "disabled";   // tanpa thread: ARM11 single core
    defVar(c.m_vars, "pcsx_rearmed_psxclock", "50");
    defVar(c.m_vars, "pcsx_rearmed_frameskip_type", "auto");
    defVar(c.m_vars, "pcsx_rearmed_frameskip_threshold", "33");
    c.m_vars["pcsx_rearmed_spu_reverb"] = "disabled";
    c.m_vars["pcsx_rearmed_spu_interpolation"] = "gaussian";   // seperti PS1 asli, tidak kasar
    c.m_vars["pcsx_rearmed_dithering"] = "disabled";
    // Pencahayaan ON + fast_lighting agar warna rumput tetap hijau tetapi ringan di ARM11
    defVar(c.m_vars, "pcsx_rearmed_gpu_unai_lighting", "enabled");
    defVar(c.m_vars, "pcsx_rearmed_gpu_unai_fast_lighting", "enabled");
    defVar(c.m_vars, "pcsx_rearmed_gpu_unai_blending", "disabled");
    defVar(c.m_vars, "pcsx_rearmed_gpu_unai_ilace_force", "disabled");
    defVar(c.m_vars, "pcsx_rearmed_show_bios_bootlogo", "enabled");
    retro_set_environment(envCb);
    retro_set_video_refresh(videoCb);
    retro_set_audio_sample(audioCb);
    retro_set_audio_sample_batch(audioBatchCb);
    retro_set_input_poll(pollCb);
    retro_set_input_state(inputCb);
    logPrint("retro_init...");
    retro_init();
    logPrint("retro_init ok; retro_load_game...");
    QByteArray p = iso.toLocal8Bit();
    retro_game_info gi; memset(&gi, 0, sizeof gi); gi.path = p.constData();
    if (!retro_load_game(&gi)) { logPrint("retro_load_game GAGAL"); retro_deinit(); if (c.m_drcGuard) QFile::remove(c.guardPath()); return false; }
    logPrint("retro_load_game ok");
    retro_system_av_info av; retro_get_system_av_info(&av);
    m_fps = av.timing.fps > 1 ? av.timing.fps : 60.0;
    QAudioFormat f; f.setFrequency((int)av.timing.sample_rate); f.setChannels(2); f.setSampleSize(16);
    f.setCodec("audio/pcm"); f.setByteOrder(QAudioFormat::LittleEndian); f.setSampleType(QAudioFormat::SignedInt);
    g_ao = new QAudioOutput(f); g_ao->setBufferSize(24576); g_aio = g_ao->start();
    c.m_abuf.clear();
    logPrint("audio ok, mulai berjalan");
    m_running = true; return true;
}
void Core::unload() { if (!m_running) return; if (m_drcGuard) { QFile::remove(guardPath()); m_drcGuard = false; } m_absCb = 0; retro_unload_game(); retro_deinit(); m_running = false;
    if (g_ao) { g_ao->stop(); delete g_ao; g_ao = 0; g_aio = 0; } }
void Core::runFrame() {
    if (!m_running) return;
    if (m_absCb && g_ao) {                          // laporkan isi buffer audio -> auto frameskip core
        int bs = g_ao->bufferSize();
        int used = bs - g_ao->bytesFree();
        unsigned occ = bs > 0 ? (unsigned)((used * 100) / bs) : 0;
        m_absCb(true, occ, occ < 30);
    }
    retro_run();
    drainAudio(m_abuf);
    if (m_drcGuard && ++m_okFrames >= 180) {       // 180 frame lolos -> dynarec dianggap aman
        QFile::remove(guardPath()); m_drcGuard = false; logPrint("180 frame OK, guard dihapus");
    }
}

QString Core::statePath(int slot) const {
    return QString::fromLocal8Bit(m_save.constData()) + "/" + m_stateName + ".st" + QString::number(slot);
}

bool Core::saveState(int slot) {
    if (!m_running) return false;
    size_t n = retro_serialize_size();
    if (!n) return false;
    QByteArray buf; buf.resize((int)n);
    if (buf.size() != (int)n) return false;
    if (!retro_serialize(buf.data(), n)) return false;
    QString path = statePath(slot);
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    qint64 w = f.write(buf);
    f.close();
    return w == buf.size();
}

bool Core::loadState(int slot) {
    if (!m_running) return false;
    QFile f(statePath(slot));
    if (!f.open(QIODevice::ReadOnly)) return false;
    QByteArray buf = f.readAll();
    f.close();
    if (buf.isEmpty()) return false;
    return retro_unserialize(buf.constData(), (size_t)buf.size());
}
void Core::setButton(unsigned id, bool down) { if (id < 16) m_pad[id] = down ? 1 : 0; }
