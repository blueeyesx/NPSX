#pragma once
#include <QWidget>
#include <QTimer>
#include <QTime>
#include <QMap>
#include <QList>
#include <QString>
#include <QImage>
#include <QPixmap>

enum {
    G_DPAD = 0, G_ACTION, G_L1, G_R1, G_SELECT, G_MENU, G_PAD, G_L2, G_START, G_R2,
    G_COUNT
};

class EmuWidget : public QWidget {
    Q_OBJECT
public:
    EmuWidget(QWidget* p = 0);
    bool start(const QString& path);
    void stop();
signals: void exited();      // kembali ke daftar game
protected:
    void paintEvent(QPaintEvent*); void keyPressEvent(QKeyEvent*); void keyReleaseEvent(QKeyEvent*);
    bool event(QEvent*);
private slots: void frame(); void navTick();
private:
    struct Btn { QRect r; unsigned id; const char* label; int grp; int kind; int sym; };
    struct Item { QRect r; int id; };
    QList<Btn> m_btns; QList<Item> m_items;
    QTimer m_t, m_navT; QTime m_clock; qint64 m_next;
    QTime m_hit;
    bool m_showPad, m_menuOpen, m_touchSeen;
    int m_sel;                      // indeks item terpilih pada m_items
    int m_page;                     // 0 menu utama, 1 pengaturan, 2 atur tombol fisik, 3 tombol layar
    int m_waitAct;                  // >=0: menunggu penekanan tombol fisik untuk aksi ini
    QMap<int, unsigned> m_keymap;   // kode tombol fisik -> id joypad
    // Setelan (disimpan lewat QSettings)
    bool m_light, m_blend, m_fastGpu, m_showFps, m_bootlogo;
    int m_skip, m_slot, m_view, m_vol, m_padSize, m_padOpIdx, m_clockIdx;
    bool m_editing, m_needClear;
    int m_dragGrp;
    QPoint m_dragStart, m_dragOff0;
    QPoint m_off[G_COUNT];
    QRect m_dpadRect, m_lastDrawRect;
    QList<QPixmap> m_pmIdle, m_pmDown;
    QPixmap m_dpadBase, m_pmPad, m_pmMenu, m_pmFps;
    int m_fpsRun, m_fpsDraw; qint64 m_fpsT; QString m_fpsText;
    quint32 m_lastFc; int m_navKey; QString m_msg;

    void layoutButtons(); void buildPadPixmaps(); void layoutMenu();
    void applyTouch(const QList<QPoint>& pts);
    unsigned keyToId(int key) const;
    QRect menuBtnRect() const; QRect padBtnRect() const; QRect groupRect(int g) const;
    QRect editDoneRect() const; QRect editResetRect() const;
    bool hitUtility(const QPoint& pos);
    void releaseAll();
    void loadSettings(); void saveSettings(); void applySettings();
    void defaultKeys(); void loadKeys(); void saveKeys(); void bindKey(int act, int key);
    QString keysText(unsigned id) const;
    void openMenu(); void closeMenu(); void goPage(int page, int sel = 0); void backPage();
    void beginEdit(); void endEdit(); void clampGroup(int g); void resetOffsets();
    void editPress(const QPoint& pos); void editMove(const QPoint& pos); void editRelease();
    void activate(int id); void menuTap(const QPoint& pos); void navStep(int k);
    QString itemText(int id) const; QString pageTitle() const;
    void togglePad();
    QRect targetRect(const QImage& f) const;
    static void drawFace(QPainter& p, const QRect& r, int sym, bool down);
    static void drawShoulder(QPainter& p, const QRect& r, const char* label, bool down);
    static void drawSys(QPainter& p, const QRect& r, const char* label, bool down);
    static void drawPill(QPainter& p, const QRect& r, const QString& text, int px);
    static void drawDpadBase(QPainter& p, const QRect& r);
};
