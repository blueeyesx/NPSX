#pragma once
#include <QWidget>
#include <QTimer>
#include "library.h"
class CoverFlow : public QWidget {
    Q_OBJECT
public:
    CoverFlow(QWidget* p = 0);
    void setGames(const QList<Game>& g) { m_games = g; m_target = 0; m_pos = 0; update(); }
signals:
    void launch(const QString& path);
    void quitRequested();
protected:
    void paintEvent(QPaintEvent*); void keyPressEvent(QKeyEvent*);
    void mousePressEvent(QMouseEvent*); void mouseMoveEvent(QMouseEvent*); void mouseReleaseEvent(QMouseEvent*);
private slots: void tick();
private:
    QList<Game> m_games; qreal m_pos, m_target; QTimer m_t;
    QPoint m_press; qreal m_pressPos; bool m_drag;
    QRect exitRect() const { return QRect(width() - 8 - 64, height() - 8 - 54, 64, 54); }   // pojok kanan bawah
    int coverSize() const { return qMin(width(), height()) * 55 / 100; }
};
