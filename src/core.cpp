#include "core.h"
#include "prof.h"
#include <QFile>
#include <QDir>
#include <QFileInfo>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>
#include <QIODevice>
#include <QTime>
// Log ke E:\PS1\npsx.log (di-flush tiap baris, supaya tetap ada walau aplikasi crash)
static FILE* g_log = 0;
static bool g_logOn = true;
static void logOpen() { if (g_log) fclose(g_log); g_log = g_logOn ? fopen("E:/PS1/npsx.log", "w") : 0; }
// Menu CPU > Log: OFF menutup berkas sehingga tidak ada penulisan sama sekali.
void npsx_log_enable(bool on) {
    if (on == g_logOn) return;
    g_logOn = on;
    if (!on && g_log) { fclose(g_log); g_log = 0; }
    else if (on && !g_log) g_log = fopen("E:/PS1/npsx.log", "a");
}
static void logPrint(const char* fmt, ...) {
    if (!g_log) return;
    va_list ap; va_start(ap, fmt); vfprintf(g_log, fmt, ap); va_end(ap);
    fputc('\n', g_log); fflush(g_log);
}
// Dipakai frontend (emuwidget.cpp) untuk menulis diagnostik sentuhan ke npsx.log
void npsx_log(const char* fmt, ...) {
    if (!g_log) return;
    va_list ap; va_start(ap, fmt); vfprintf(g_log, fmt, ap); va_end(ap);
    fputc('\n', g_log); fflush(g_log);
}
static void RETRO_CALLCONV coreLogCb(enum retro_log_level, const char* fmt, ...) {
    if (!g_log) return;
    va_list ap; va_start(ap, fmt); vfprintf(g_log, fmt, ap); va_end(ap);
    fflush(g_log);
}
extern "C" {
int  npsx_audio_open(int rate);
void npsx_audio_close();
void npsx_audio_write(const void* data, int bytes);
int  npsx_audio_fill();
void npsx_audio_stats(int* underruns, int* dropped);
}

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
        if (v->key && !c.m_asked.contains(v->key)) { c.m_asked.insert(v->key, true); logPrint("opsi core: %s", v->key); }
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

static inline quint32 rgb565to32(quint32 a) {
    quint32 x = ((a & 0xF800u) << 8) | ((a & 0x07E0u) << 5) | ((a & 0x001Fu) << 3);
    return 0xFF000000u | x | ((x >> 5) & 0x070007u) | ((x >> 6) & 0x000300u);
}

// Perbesar 320x240 RGB565 -> 640x480 RGB32 dengan bilinear (faktor 2, pusat piksel setengah-bergeser).
// Horizontal dulu ke 3 baris sementara, lalu campur vertikal 3:1 (SWAR per kanal, tanpa pembagian).
static void bilinear2xRgb565(const char* src, size_t pitch, char* dst, size_t dstPitch) {
    static quint32 hb[3][640];
    static quint32 row32[320];
    const quint32 M = 0x003F3F3Fu;
    int ip = 0, ic = 1, in = 2;                   // indeks prev, cur, next
    // H(j): baris j disaring horizontal ke hb[slot]
    #define NPSX_HROW(J, SLOT) { \
        const quint16* s16 = (const quint16*)(src + (size_t)(J) * pitch); \
        for (int x = 0; x < 320; ++x) row32[x] = rgb565to32(s16[x]); \
        quint32* o = hb[SLOT]; \
        for (int x = 0; x < 320; ++x) { \
            const quint32 s = row32[x]; \
            const quint32 l = x ? row32[x - 1] : s; \
            const quint32 r = x < 319 ? row32[x + 1] : s; \
            const quint32 b = s - ((s >> 2) & M); \
            o[2 * x]     = b + ((l >> 2) & M); \
            o[2 * x + 1] = b + ((r >> 2) & M); \
        } }
    NPSX_HROW(0, ic);
    NPSX_HROW(1, in);
    for (int j = 0; j < 240; ++j) {
        const quint32* prev = (j == 0) ? hb[ic] : hb[ip];
        const quint32* cur  = hb[ic];
        const quint32* next = (j == 239) ? hb[ic] : hb[in];
        quint32* d0 = (quint32*)(dst + (size_t)(2 * j) * dstPitch);
        quint32* d1 = (quint32*)(dst + (size_t)(2 * j + 1) * dstPitch);
        for (int x = 0; x < 640; ++x) {
            const quint32 a = cur[x];
            const quint32 b = a - ((a >> 2) & M);
            d0[x] = b + ((prev[x] >> 2) & M);
            d1[x] = b + ((next[x] >> 2) & M);
        }
        if (j < 239) {
            const int t = ip; ip = ic; ic = in; in = t;      // geser: prev<-cur, cur<-next
            if (j + 2 < 240) NPSX_HROW(j + 2, in);
        }
    }
    #undef NPSX_HROW
}

// Kunci FPS. Core PCSX-ReARMed MEMBUKA ULANG plugin GPU (GPU_close/GPU_open) tiap variabel berubah saat game berjalan, jadi variabel
// tidak boleh diganti per frame (itu penyebab layar kedip). Karena itu frameskip core hanya dipakai bila fps core / target = bilangan
// bulat (60/30/20/15/10): variabel diatur SEKALI. Target lain hanya dibatasi di sisi tampilan (lihat EmuWidget::frame).
void Core::updateLock() {
    m_lockCore = false; m_lockIv = 0;
    if (m_lockFps <= 0) return;
    const double n = m_fps / m_lockFps;
    const int r = (int)(n + 0.5);
    if (r >= 2 && n > r - 0.03 && n < r + 0.03) { m_lockCore = true; m_lockIv = r - 1; }
    if (m_lockCore) {
        setVar("pcsx_rearmed_frameskip_type", "fixed_interval");
        setVar("pcsx_rearmed_frameskip_interval", QByteArray::number(m_lockIv).constData());
    } else {
        setVar("pcsx_rearmed_frameskip_type", "disabled");
    }
}

// Deinterlacing untuk gambar RGB565 480 baris. Blend: rata-rata dua baris berurutan. Bob: satu field digandakan, bergantian. Disabled: berkedip.
static void deinterlace565(const uchar* src, size_t pitch, quint16* dst, unsigned w, unsigned h, int mode, int field) {
    for (unsigned y = 0; y < h; ++y, dst += w) {
        if (mode == 1) {
            const quint16* a = (const quint16*)(src + y * pitch);
            const quint16* b = (const quint16*)(src + (y + 1 < h ? y + 1 : y) * pitch);
            for (unsigned x = 0; x < w; ++x)
                dst[x] = (quint16)(((a[x] & 0xF7DE) >> 1) + ((b[x] & 0xF7DE) >> 1) + (a[x] & b[x] & 0x0821));
        } else if (mode == 3) {                 // Disabled: hanya baris field aktif, baris lain hitam -> berkedip
            if ((y & 1u) == (unsigned)field) memcpy(dst, src + y * pitch, w * 2);
            else memset(dst, 0, w * 2);
        } else {
            unsigned sy = (y & ~1u) + field;
            if (sy >= h) sy = h - 1;
            memcpy(dst, src + sy * pitch, w * 2);
        }
    }
}

void Core::videoCb(const void* d, unsigned w, unsigned h, size_t pitch) {
    npsx_prof_video(d, w, h);
    Core& c = get();
    if (!d) { c.m_sinceNull = 0; ++c.m_skipRun; return; }            // frame di-skip oleh core
    ++c.m_sinceNull;
    ProfScope prof(PROF_VIDEO);
    if (c.m_skipRun > 0) c.m_hsToggle = !c.m_hsToggle;   // selesai satu rangkaian skip: ganti batas 1 <-> 2
    c.m_skipRun = 0;
    if (c.m_inBoot) {   // BIOS dianggap selesai saat layar 640 kembali ke resolusi game
        ++c.m_bootCount;
        if (w >= 512 && h > 256) c.m_seenHi = true;
        else if (c.m_seenHi || c.m_bootCount > 600) c.m_inBoot = false;
        if (c.m_bootCount > 1800) c.m_inBoot = false;   // pengaman (game yang tetap hi-res)
    }
    // Saat mengejar (2 frame per tick) hanya gambar terakhir yang tampil: jangan salin yang pertama.
    // Hanya bila core sedang tidak men-skip frame, agar layar tidak pernah kehilangan gambar.
    if (c.m_willRepeat && !c.m_convSkipped && !c.m_deint && c.m_sinceNull > 8) { c.m_convSkipped = true; return; }
    c.m_convSkipped = false;
    if (c.m_deint && h > 256 && w && c.m_fmt == RETRO_PIXEL_FORMAT_RGB565) {
        c.m_dbuf.resize(w * h * 2);
        c.m_field ^= 1;
        deinterlace565((const uchar*)d, pitch, (quint16*)c.m_dbuf.data(), w, h, c.m_deint, c.m_field);
        d = c.m_dbuf.constData(); pitch = w * 2;
    }
    const bool use16 = c.m_rgb16 || (c.m_boot16 && c.m_inBoot);
    if (c.m_bilinear && c.m_fmt != RETRO_PIXEL_FORMAT_XRGB8888 && !c.m_raw && w == 320 && h == 240) {
        if (c.m_frame.width() != 640 || c.m_frame.height() != 480 || c.m_frame.format() != QImage::Format_RGB32)
            c.m_frame = QImage(640, 480, QImage::Format_RGB32);
        bilinear2xRgb565((const char*)d, pitch, (char*)c.m_frame.bits(), (size_t)c.m_frame.bytesPerLine());
        c.m_frames++;
        return;
    }
    if (c.m_fmt != RETRO_PIXEL_FORMAT_XRGB8888 && !c.m_raw && c.m_full32 && w && h && w <= 640 && h <= 480) {
        // Satu kali proses: konversi + perbesar ke 640x480, sehingga Qt tinggal menyalin 1:1
        if (c.m_frame.width() != 640 || c.m_frame.height() != 480 || c.m_frame.format() != QImage::Format_RGB32)
            c.m_frame = QImage(640, 480, QImage::Format_RGB32);
        const unsigned stepX = (w << 16) / 640, stepY = (h << 16) / 480;
        unsigned lastY = ~0u;
        const uchar* prev = 0;
        for (unsigned y = 0; y < 480; y++) {
            uchar* line = c.m_frame.scanLine(y);
            const unsigned sy = (y * stepY) >> 16;
            if (sy == lastY) { memcpy(line, prev, 640 * 4); continue; }   // baris kembar: salin saja
            const quint16* src = (const quint16*)((const char*)d + sy * pitch);
            quint32* dst = (quint32*)line;
            if (w == 320) {
                for (unsigned x = 0; x < 320; x++, dst += 2) { const quint32 p = rgb565to32(src[x]); dst[0] = p; dst[1] = p; }
            } else if (w == 640) {
                for (unsigned x = 0; x < 640; x++) dst[x] = rgb565to32(src[x]);
            } else {
                for (unsigned x = 0, fx = 0; x < 640; x++, fx += stepX) dst[x] = rgb565to32(src[fx >> 16]);
            }
            lastY = sy; prev = line;
        }
        c.m_frames++;
        return;
    }
    if (c.m_fmt != RETRO_PIXEL_FORMAT_XRGB8888 && use16 && !c.m_raw) {
        // Fast 2x integer scaling (320x240 -> 640x480) agar Qt menggambar 1:1 tanpa stretch-blitter
        const unsigned scale2x = (!c.m_native && w <= 320 && h <= 240) ? 2 : 1;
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
// Limiter sebenarnya: bila puncak blok akan melewati batas, penguatan diturunkan untuk seluruh
// blok (bentuk gelombang tetap utuh), lalu naik lagi perlahan. Tidak ada pemotongan puncak.
static int g_gain = 256;           // 8.8 fixed point

size_t Core::audioBatchCb(const int16_t* d, size_t frames) {
    ProfScope prof(PROF_AUDIO);
    Core& c = get();
    const int samples = (int)frames * 2;
    if (samples <= 0) return frames;
    c.m_abuf.resize(samples * 2);
    int16_t* o = (int16_t*)c.m_abuf.data();
    int peak = 1;
    for (int i = 0; i < samples; i++) { int a = d[i] < 0 ? -d[i] : d[i]; if (a > peak) peak = a; }
    const int want = c.m_vol * 256 / 100;
    int target = (32500 * 256) / peak;
    if (target > want) target = want;
    int from = g_gain, to = target;
    if (target < g_gain) from = target;                       // turun seketika
    else to = g_gain + (target - g_gain + 15) / 16;           // naik bertahap
    // ARM1176 tidak punya instruksi bagi: cukup satu pembagian per blok (fixed point 16.16)
    int g16 = from * 65536;
    const int step16 = (to - from) * 65536 / samples;
    for (int i = 0; i < samples; i++, g16 += step16) o[i] = (int16_t)((d[i] * (g16 >> 16)) >> 8);
    g_gain = to;
    npsx_audio_write(o, samples * 2);
    return frames;
}
void Core::pollCb() {}
static const unsigned NPSX_DUALSHOCK = RETRO_DEVICE_SUBCLASS(RETRO_DEVICE_ANALOG, 1);
void Core::setStick(int s, int x, int y) { if (s == 0 || s == 1) { m_axis[s][0] = x; m_axis[s][1] = y; } }
void Core::setAnalogPad(bool on) {
    if (on == m_analogPad) return;
    m_analogPad = on;
    if (m_running) retro_set_controller_port_device(0, on ? NPSX_DUALSHOCK : RETRO_DEVICE_JOYPAD);
}
int16_t Core::inputCb(unsigned port, unsigned dev, unsigned index, unsigned id) {
    if (port == 0 && dev == RETRO_DEVICE_ANALOG && index < 2 && id < 2) {
        if (index == 0 && get().m_key[id]) return (int16_t)get().m_key[id];   // arah fisik didahulukan
        return (int16_t)get().m_axis[index][id];
    }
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
    c.m_asked.clear();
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
    defVar(c.m_vars, "pcsx_rearmed_spu_interpolation", "gaussian");   // bisa diganti di menu CPU
    defVar(c.m_vars, "pcsx_rearmed_dithering", "disabled");   // diatur dari menu Video
    // Pencahayaan ON + fast_lighting agar warna rumput tetap hijau tetapi ringan di ARM11
    defVar(c.m_vars, "pcsx_rearmed_gpu_unai_lighting", "enabled");
    defVar(c.m_vars, "pcsx_rearmed_gpu_unai_fast_lighting", "enabled");
    defVar(c.m_vars, "pcsx_rearmed_gpu_unai_blending", "disabled");
    defVar(c.m_vars, "pcsx_rearmed_gpu_unai_ilace_force", "disabled");
    defVar(c.m_vars, "pcsx_rearmed_show_bios_bootlogo", "enabled");
    c.m_inBoot = c.m_vars.value("pcsx_rearmed_show_bios_bootlogo") == "enabled";
    c.m_seenHi = false; c.m_bootCount = 0;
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
    if (c.m_analogPad) retro_set_controller_port_device(0, NPSX_DUALSHOCK);
    retro_system_av_info av; retro_get_system_av_info(&av);
    m_fps = av.timing.fps > 1 ? av.timing.fps : 60.0;
    if (m_lockFps > 0) updateLock();   // fps core sudah diketahui (NTSC 60 / PAL 50)
    g_gain = 256;
    if (!npsx_audio_open((int)av.timing.sample_rate)) logPrint("audio gagal dibuka");
    logPrint("audio ok, mulai berjalan");
    m_running = true; return true;
}
void Core::unload() { if (!m_running) return; if (m_drcGuard) { QFile::remove(guardPath()); m_drcGuard = false; } m_absCb = 0; retro_unload_game(); retro_deinit(); m_running = false;
    npsx_audio_close(); }
void Core::runFrame() {
    if (!m_running) return;
    if (m_absCb) {                                  // laporkan isi buffer audio -> auto frameskip core
        unsigned occ = (unsigned)npsx_audio_fill();
        bool under = occ < 30;
        // Frameskip 1.5: batas lompat digilir 1 <-> 2 lewat sinyal ini, opsi core tidak diubah-ubah
        if (m_halfSkip) under = (m_hsForced || under) && m_skipRun < (m_hsToggle ? 2 : 1);
        m_absCb(true, occ, under);
    }
    npsx_prof_frame();
    { ProfScope prof(PROF_RUN); retro_run(); }
    static unsigned s_n = 0;                        // catatan audio tiap ~10 detik
    if (++s_n % 600 == 0) {
        int u = 0, x = 0; npsx_audio_stats(&u, &x);
        static QTime s_t;
        const int ms = s_t.isNull() ? 0 : s_t.restart();
        if (!ms) s_t.start();
        logPrint("audio: kosong=%d penuh=%d gain=%d%% fps=%d", u, x, g_gain * 100 / 256, ms > 0 ? 600000 / ms : 0);
    }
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
    m_inBoot = false;   // state berada di dalam game, bukan di BIOS
    QFile f(statePath(slot));
    if (!f.open(QIODevice::ReadOnly)) return false;
    QByteArray buf = f.readAll();
    f.close();
    if (buf.isEmpty()) return false;
    return retro_unserialize(buf.constData(), (size_t)buf.size());
}
void Core::setButton(unsigned id, bool down) { if (id < 16) m_pad[id] = down ? 1 : 0; }
