#pragma once
#include <QString>
#include <QImage>
#include <QByteArray>
#include <QtGlobal>
#include <QMap>
#include "libretro.h"

// Pembungkus tipis libretro API (core di-link statis).
class Core {
public:
    static Core& get();
    bool load(const QString& isoPath, const QString& sysDir, const QString& saveDir);
    void unload();
    void runFrame();                 // satu frame emulasi
    void setWillRepeat(bool on) { m_willRepeat = on; }   // true: frame berikutnya segera menyusul, gambar ini tidak akan tampil
    void setButton(unsigned id, bool down);
    void setAnalogPad(bool on);                          // true = DualShock, false = pad digital
    void setKeyStick(int x, int y) { m_key[0] = x; m_key[1] = y; }   // tombol fisik sebagai analog kiri
    void setStick(int stick, int x, int y);              // stick 0 kiri, 1 kanan; -32767..32767
    bool pressed(unsigned id) const { return id < 16 && m_pad[id] != 0; }   // untuk efek tombol ditekan
    const QImage& frame() const { return m_frame; }
    bool running() const { return m_running; }
    double fps() const { return m_fps; }
    void setVolume(int pct) { m_vol = pct < 0 ? 0 : (pct > 400 ? 400 : pct); }   // 0..400 (>100 = penguat)
    int cpuClock() const { return m_cpuClk; }
    void setCpuClock(int v) {
        if (v < 1) v = 1;
        if (v > 175) v = 175;
        m_cpuClk = v;
        setVar("pcsx_rearmed_psxclock", QByteArray::number(v).constData());
    }
    // Dynarec (ari64): butuh code chunk Symbian; bila gagal dibuat otomatis kembali ke interpreter
    bool dynarec() const { return m_dynarec; }
    bool dynarecSupported() const;
    bool dynarecCrashed() const { return m_drcCrashed; }   // sesi sebelumnya crash dgn dynarec -> dimatikan otomatis
    void setDynarec(bool on);
    void setRgb16(bool on) {
        if (m_rgb16 == on) return;
        m_rgb16 = on;
        if (!m_frame.isNull() && m_fmt != RETRO_PIXEL_FORMAT_XRGB8888)
            m_frame = m_frame.convertToFormat(on ? QImage::Format_RGB16 : QImage::Format_RGB32);
    }
    // mode mentah: frame diberikan apa adanya (RGB32, resolusi asli PSX) agar bisa difilter
    void setBoot16(bool on) { m_boot16 = on; }           // paksa 16-bit hanya selama booting BIOS
    void setNative(bool on) { m_native = on; }          // 1:1 : jangan perbesar 2x di jalur 16-bit
    void setFull32(bool on) { m_full32 = on; }          // 4:3 : keluaran langsung 640x480 32-bit
    void setBilinear(bool on) { m_bilinear = on; }      // 4:3 (32-bit) + Bilinear
    void setRaw(bool on) { m_raw = on; }
    // Deinterlacing (hanya gambar 480 baris): 0 Progressive, 1 Blend, 2 Bob, 3 Disabled
    void setDeint(int m) { m_deint = m; }
    // true bila core pernah meminta opsi ini (artinya opsi didukung)
    bool queried(const char* k) const { return m_asked.contains(QByteArray(k)); }
    quint32 frameCount() const { return m_frames; }          // naik tiap frame baru yang digambar core
    // Save/Load state (slot 1..N) -> <saveDir>/<nama game>.stN
    QString statePath(int slot) const;
    bool saveState(int slot);
    bool loadState(int slot);
    // ubah opsi core (berlaku langsung saat game berjalan, ditandai dirty)
    // Frameskip 1.5: interval core digilir 1 <-> 2 tiap frame yang digambar (rata-rata 1,5 frame dilompati)
    void setHalfSkip(bool on, bool forced) { m_halfSkip = on; m_hsForced = forced; m_hsToggle = false; m_skipRun = 0; }
    // Kunci FPS: batasi laju GAMBAR (game tetap berjalan penuh). 0 = OFF. Skip dibagi rata lewat frameskip core.
    void setFpsLock(int t) { m_lockFps = t < 0 ? 0 : t; updateLock(); }
    void updateLock();                 // tentukan apakah target bisa dicapai lewat frameskip core (kelipatan bulat) atau hanya lewat pembatas tampilan
    bool lockCore() const { return m_lockCore; }
    void setVar(const char* k, const char* v) { m_vars[QByteArray(k)] = QByteArray(v); m_dirty = true; }

    // callback libretro (public krn dipanggil C)
    static bool envCb(unsigned cmd, void* data);
    static void videoCb(const void* d, unsigned w, unsigned h, size_t pitch);
    static void audioCb(int16_t, int16_t);
    static size_t audioBatchCb(const int16_t* d, size_t frames);
    static void pollCb();
    static int16_t inputCb(unsigned port, unsigned dev, unsigned idx, unsigned id);
private:
    Core() : m_running(false), m_fmt(RETRO_PIXEL_FORMAT_RGB565), m_fps(60.0), m_dirty(false), m_rgb16(true), m_raw(false), m_native(false), m_full32(false), m_bilinear(false), m_boot16(false), m_inBoot(false), m_seenHi(false), m_bootCount(0), m_frames(0), m_absCb(0), m_vol(50), m_cpuClk(50), m_dynarec(false), m_drcGuard(false), m_drcCrashed(false), m_okFrames(0), m_halfSkip(false), m_hsToggle(false), m_hsForced(false), m_skipRun(0), m_willRepeat(false), m_convSkipped(false), m_sinceNull(0), m_lockFps(0), m_lockIv(0), m_lockCore(false), m_deint(0), m_field(0) { for(int i=0;i<16;i++) m_pad[i]=0; m_axis[0][0]=m_axis[0][1]=m_axis[1][0]=m_axis[1][1]=0; m_key[0]=m_key[1]=0; m_analogPad=false; }
    bool m_halfSkip, m_hsToggle;
    bool m_hsForced; int m_skipRun;
    bool m_willRepeat, m_convSkipped; unsigned m_sinceNull;
    int m_deint, m_field; QByteArray m_dbuf;
    QMap<QByteArray, bool> m_asked;
    int m_lockFps, m_lockIv; bool m_lockCore;
    bool m_running; int m_fmt; double m_fps; bool m_dirty; bool m_rgb16; bool m_raw;
    bool m_native; bool m_full32; bool m_bilinear; bool m_boot16; bool m_inBoot; bool m_seenHi; int m_bootCount;
    quint32 m_frames; QString m_stateName;
    int m_vol; int m_cpuClk; bool m_dynarec; bool m_drcGuard; bool m_drcCrashed; int m_okFrames;
    QString guardPath() const; QByteArray m_abuf;
    void (*m_absCb)(bool, unsigned, bool);                  // audio buffer status (agar auto-frameskip aktif)
    QImage m_frame; QByteArray m_sys, m_save;
    int m_pad[16];
    int m_axis[2][2]; int m_key[2]; bool m_analogPad;
    QMap<QByteArray, QByteArray> m_vars;
    friend class AudioOut;
};
