#pragma once
#include <QWidget>
#include <QTimer>
#include <QTime>
#include <QMap>
#include <QList>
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
    int m_sel;
    // Setelan (disimpan lewat QSettings)
    bool m_light, m_blend, m_bootlogo; int m_skip;

    void layoutButtons(); void layoutMenu();
    void applyTouch(const QList<QPoint>& pts);
    unsigned keyToId(int key) const;
    QRect menuBtnRect() const; QRect padBtnRect() const;
    bool hitUtility(const QPoint& pos);
    void releaseAll();
    void loadSettings(); void saveSettings(); void applySettings();
    void openMenu(); void closeMenu(); void activate(int id); void menuTap(const QPoint& pos);
    QString itemText(int id) const;
    void togglePad();
};
