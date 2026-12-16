#pragma once
#include <QWidget>
#include <QTimer>
#include <QTime>
#include <QMap>
#include <QList>
#include <QString>
#include <QImage>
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
private slots: void frame();
private:
    struct Btn { QRect r; unsigned id; const char* label; };
    struct Item { QRect r; int id; };
    QList<Btn> m_btns; QList<Item> m_items;
    QTimer m_t; QTime m_clock; qint64 m_next;
    QTime m_hit;
    bool m_showPad, m_menuOpen, m_touchSeen;
    int m_sel;                      // indeks item terpilih pada m_items
    int m_page;                     // 0 menu utama, 1 pengaturan, 2 atur tombol fisik
    int m_waitAct;                  // >=0: menunggu penekanan tombol fisik untuk aksi ini
    QMap<int, unsigned> m_keymap;   // kode tombol fisik -> id joypad
    // Setelan (disimpan lewat QSettings)
    bool m_light, m_blend, m_bootlogo; int m_skip, m_slot, m_view, m_vol;
    quint32 m_lastFc; QString m_msg;

    void layoutButtons(); void layoutMenu();
    void applyTouch(const QList<QPoint>& pts);
    unsigned keyToId(int key) const;
    QRect menuBtnRect() const; QRect padBtnRect() const;
    bool hitUtility(const QPoint& pos);
    void releaseAll();
    void loadSettings(); void saveSettings(); void applySettings();
    void defaultKeys(); void loadKeys(); void saveKeys(); void bindKey(int act, int key);
    QString keysText(unsigned id) const;
    void openMenu(); void closeMenu(); void goPage(int page, int sel = 0);
    void activate(int id); void menuTap(const QPoint& pos);
    QString itemText(int id) const; QString pageTitle() const;
    void togglePad();
    QRect targetRect(const QImage& f) const;
};
