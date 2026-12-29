#pragma once
#include <QWidget>
#include <QTimer>
#include <QTime>
#include <QMap>
#include <QList>
#include <QPair>
#include <QString>
#include <QImage>
#include <QPixmap>
#include <QPoint>
#include <QRect>
#include <QPainter>
#include <QPaintDevice>

// Kelompok tombol layar yang posisinya bisa digeser
// Urutan angka dipertahankan agar posisi tersimpan lama tetap cocok (2=L1, 3=R1, 4=Select, 5=MENU, 6=PAD)
enum { G_DPAD = 0, G_ACTION, G_L1, G_R1, G_SELECT, G_MENU, G_PAD, G_L2, G_START, G_R2, G_MACRO1, G_MACRO2, G_LSTICK, G_RSTICK, G_SWAP, G_COUNT };

class GlSurface;   // permukaan OpenGL ES (QGLWidget), hanya dibuat bila GPU = ON

class EmuWidget : public QWidget {
    Q_OBJECT
    friend class GlSurface;
public:
    EmuWidget(QWidget* p = 0);
    // Multitouch asli Symbian: dipanggil dari QApplication::symbianEventFilter (main.cpp).
    // kind: 0 = jari turun, 1 = geser, 2 = angkat; num = nomor jari; x,y = koordinat jendela.
    static void nativePointer(int num, int kind, int x, int y);
    static void nativeKey(int type, int scan, int repeats);   // diagnostik: tombol fisik mentah dari window server
    bool start(const QString& path);
    void stop();
signals: void exited();      // kembali ke daftar game
protected:
    void paintEvent(QPaintEvent*); void keyPressEvent(QKeyEvent*); void keyReleaseEvent(QKeyEvent*);
    bool event(QEvent*);
private slots: void frame(); void navTick(); void glGuardOff(); void glFailed(); void glRebuild(); void glWatch();
private:
    struct Btn { QRect r; unsigned id; const char* label; int grp; int kind; int sym; };
    struct Item { QRect r; int id; };
    QList<Btn> m_btns; QList<Item> m_items;
    QList<QPixmap> m_pmIdle, m_pmDown;     // gambar tombol sudah dirender (ringan saat main)
    QPixmap m_dpadBase; QRect m_dpadRect;
    QPixmap m_pmPad, m_pmMenu, m_pmFps;             // pil PAD & MENU hasil cache
    QTimer m_t; QTime m_clock; qint64 m_next;
    QTime m_hit;
    int m_fpsRun, m_fpsDraw; qint64 m_fpsT; QString m_fpsText;   // penghitung FPS
    bool m_showPad, m_menuOpen, m_touchSeen; int m_padMode;
    int m_sel;                      // indeks item terpilih pada m_items
    int m_page;                     // 0 menu utama, 1 pengaturan, 2 tombol fisik, 3 tombol layar
    int m_waitAct;                  // >=0: menunggu penekanan tombol fisik untuk aksi ini
    QMap<int, unsigned> m_keymap;   // kode tombol fisik -> id joypad
    // Setelan (disimpan lewat QSettings)
    bool m_light, m_blend, m_fastGpu, m_showFps, m_showLog, m_bootlogo, m_stretch; int m_skip; bool m_autoSkip, m_noBlend, m_simpleSnd; int m_slot, m_view, m_vol, m_logMode;
    int m_filter;                   // filter video (FLT_*)
    QImage m_fimg; quint32 m_fimgFc; int m_fimgEff; QSize m_fimgSrc, m_fimgTgt;   // cache hasil filter
    int m_padSize, m_padOpIdx;      // ukuran & transparansi tombol layar
    // Tombol makro: tap sekali = ditahan terus, tap lagi = dilepas (seperti tombol di-hold)
    int  m_macroFn[2];              // id tombol PSX yang ditahan (-1 = mati)
    bool m_macroOn[2], m_macroHeld[2];   // status tahan & apakah jari sedang menyentuh (deteksi tap)
    quint32 macroMask() const;
    void stepMacro(int i, int dir);
    void drawMacro(QPainter& p, const QRect& r, int fn, int idx, bool down);
    int m_analog;                   // 0 None, 1 Kanan, 2 Kiri, 3 Kanan & Kiri
    QRect m_stickRect[2];           // 0 kiri, 1 kanan; kosong bila tidak dipakai
    bool m_stickHeld[2]; QPoint m_stickPt[2];
    void updateSticks(QList<QPoint>& pts);
    void paintSticks(QPainter& p);
    int m_swapMode; bool m_stickMode, m_swapHeld, m_uiLayer;   // tombol beralih D-pad <-> analog kiri; m_uiLayer: lapisan GL yang di-cache
    QPixmap m_pmKnob[2];
    QRect knobRect(int i) const;
    void dynSprites(QList<QPair<QPixmap, QPoint> >& out) const;   // yang berubah saat disentuh (digambar GPU terpisah)
    QPoint m_off[G_COUNT];          // pergeseran tiap kelompok tombol layar
    // Editor posisi
    bool m_editing; int m_dragGrp; QPoint m_dragStart, m_dragOff0;
    quint32 m_lastFc; QString m_msg;
    QTimer m_navT; int m_navKey;     // tahan tombol navigasi = menu bergulir cepat

    void layoutButtons(); void layoutMenu(); void buildPadPixmaps();
    void applyTouch(const QList<QPoint>& pts);
    unsigned keyToId(int key) const;
    QRect menuBtnRect() const; QRect padBtnRect() const; QRect groupRect(int g) const;
    bool hitUtility(const QPoint& pos);
    void releaseAll();
    quint32 m_keyMask, m_touchMask;   // tombol fisik & layar sentuh dipisah, lalu di-OR
    void pushButtons();
    static EmuWidget* s_inst;
    bool m_nativeSeen; int m_nativeLog; QMap<int, QPoint> m_nat;   // jari dari event native Symbian
    void onNativePointer(int num, int kind, const QPoint& winPos);
    QList<QPair<QPoint, qint64> > m_relPts;   // jari yang baru lepas, ditahan sebentar (anti-kedip)
    void refreshTouch();
    QMap<int, QPoint> m_tpts;         // jari yang sedang menyentuh (per id), diakumulasi sendiri
    int m_dbgPts, m_dbgMaxPts; quint32 m_dbgTouchEv, m_dbgMouseEv;   // diagnostik multitouch (tampil bersama FPS)
    void loadSettings(); void saveSettings(); void applySettings();
    void defaultKeys(); void loadKeys(); void saveKeys(); void bindKey(int act, int key);
    QString keysText(unsigned id) const;
    void openMenu(); void closeMenu(); void goPage(int page, int sel = 0); void backPage();
    void activate(int id); void menuTap(const QPoint& pos);
    QString itemText(int id) const; QString pageTitle() const;
    void togglePad(); void navStep(int key);
    // GPU OpenGL ES: gambar game dikirim sebagai tekstur, GPU yang memperbesar (bilinear). Menu CPU > GPU OpenGL ES.
    void paintScene(QPainter& p, bool gl);     // seluruh gambar layar (dipakai jalur CPU & jalur GPU)
    void paintUi(QPainter& p);                 // tombol layar + FPS + overlay (semua di atas video)
    quint32 uiSig();                           // tanda perubahan tampilan tombol/FPS (untuk memutuskan unggah ulang tekstur UI)
    void paintOverlay(QPainter& p);            // FPS/log/editor/menu (teks & bentuk): selalu lewat raster, bukan GPU
    void glPaint(QPaintDevice* dev);           // dipanggil GlSurface::paintEvent
    void refresh();                            // minta gambar ulang (ke permukaan GPU bila aktif)
    void syncGl();                             // buat / hapus permukaan GPU sesuai mode tampilan OpenGL ES
    bool m_gpu, m_glBilinear, m_gpuGuard, m_vsync; int m_glFilter, m_glScanLvl;   // m_glScanLvl: 1..5; m_glFilter: 0 Bilinear, 1 Nearest-neighbor, 2 Scanlines
    void stepGlFilter(int dir);
    int m_fpsLock; double m_nextDraw;   // Kunci FPS (0 = OFF, 10..60 kelipatan 5)
    void stepFpsLock(int dir);
    int m_aspect; bool m_intScale, m_cdTurbo;   // m_aspect: 0 Asli PSX, 1 4:3, 2 16:9
    int m_dither, m_deint;              // m_dither: 0 True Color, 1 PS1 asli; m_deint: 0 Progressive, 1 Blend, 2 Bob, 3 Disabled
    bool itemDim(int id) const;           // item menu yang sedang tidak berlaku (diberi warna abu-abu)
    bool scanLvlOn() const { return m_view == 5 && m_glFilter == 2; }   // Level Scanlines hanya bisa diubah bila Tampilan = OpenGL ES dan Filter GPU = Scanlines
    QString m_gpuErr; GlSurface* m_gl; int m_glRebuilds; QTime m_glLastRebuild;
    QRect targetRect(const QImage& f) const;
    const QImage* filtered(const QImage& f, const QSize& tsz, bool& smooth);
    void stepFilter(int dir);
    // editor posisi tombol
    void beginEdit(); void endEdit(); void clampGroup(int g);
    QRect editDoneRect() const; QRect editResetRect() const;
    void editPress(const QPoint& pos); void editMove(const QPoint& pos); void editRelease();
    void resetOffsets();
    // gambar tombol
    static void drawFace(QPainter& p, const QRect& r, int sym, bool down);
    static void drawShoulder(QPainter& p, const QRect& r, const char* label, bool down);
    static void drawSys(QPainter& p, const QRect& r, const char* label, bool down);
    static void drawDpadBase(QPainter& p, const QRect& r);
    static void drawPill(QPainter& p, const QRect& r, const QString& text, int px);
};
