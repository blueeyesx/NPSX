#pragma once
#include <QWidget>
#include <QTimer>
#include <QTime>
#include <QMap>
class EmuWidget : public QWidget {
    Q_OBJECT
public:
    EmuWidget(QWidget* p = 0);
    bool start(const QString& path);
    void stop();
signals: void exited();      // kembali ke menu
protected:
    void paintEvent(QPaintEvent*); void keyPressEvent(QKeyEvent*); void keyReleaseEvent(QKeyEvent*);
    bool event(QEvent*);
private slots: void frame();
private:
    struct Btn { QRect r; unsigned id; const char* label; };
    QList<Btn> m_btns; QTimer m_t; QTime m_clock; qint64 m_next;
    void layoutButtons(); void applyTouch(const QList<QPoint>& pts);
    unsigned keyToId(int key) const;
    bool m_showPad;
};
