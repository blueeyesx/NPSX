#include "coverflow.h"
#include <QPainter>
#include <QKeyEvent>
#include <QMouseEvent>
#include <cmath>
CoverFlow::CoverFlow(QWidget* p) : QWidget(p), m_pos(0), m_target(0), m_drag(false), m_pressPos(0) {
    connect(&m_t, SIGNAL(timeout()), SLOT(tick())); m_t.start(33);
}
void CoverFlow::tick() {
    qreal d = m_target - m_pos;
    if (fabs(d) < 0.01) { if (m_pos != m_target) { m_pos = m_target; update(); } return; }
    m_pos += d * 0.3; update();
}
void CoverFlow::paintEvent(QPaintEvent*) {
    QPainter p(this); p.fillRect(rect(), Qt::black);
    if (m_games.isEmpty()) {
        p.setPen(Qt::white); p.drawText(rect(), Qt::AlignCenter | Qt::TextWordWrap,
            "Tidak ada game.\nTaruh .cue/.bin/.iso/.chd di E:\\PS1\\ atau C:\\Data\\PS1\\"); return; }
    int idx = qBound(0, (int)floor(m_target + 0.5), m_games.size() - 1);
    // judul: baris kecil + baris besar, seperti pemutar musik
    p.setPen(Qt::white);
    QFont f1("Nokia Sans S60", 11); p.setFont(f1);
    p.drawText(QRect(0, 4, width(), 22), Qt::AlignHCenter, "NPSX");
    QFont f2("Nokia Sans S60", 16, QFont::Bold); p.setFont(f2);
    p.drawText(QRect(10, 26, width() - 20, 30), Qt::AlignHCenter,
               QFontMetrics(f2).elidedText(m_games[idx].title, Qt::ElideRight, width() - 20));
    int cs = coverSize(), cy = height() * 58 / 100, cx = width() / 2;
    // gambar dari yang terjauh ke tengah
    int lo = qMax(0, idx - 3), hi = qMin(m_games.size() - 1, idx + 3);
    QList<int> order; for (int i = lo; i < idx; i++) order << i;
    for (int i = hi; i > idx; i--) order << i; order << idx;
    foreach (int i, order) {
        qreal off = i - m_pos, a = qMin(fabs(off), (qreal)1.0);
        qreal w = cs * (1.0 - 0.45 * a), h = cs * (1.0 - 0.25 * a);
        qreal x = cx + off * cs * 0.42 + (off > 0 ? 1 : (off < 0 ? -1 : 0)) * a * cs * 0.35;
        QRectF r(x - w / 2, cy - h / 2, w, h);
        p.setOpacity(1.0 - 0.15 * qMin(fabs(off), (qreal)3));
        p.drawPixmap(r, m_games[i].cover, QRectF(m_games[i].cover.rect()));
        // refleksi sederhana
        p.setOpacity(0.18); QRectF rr(r.left(), r.bottom() + 2, r.width(), r.height() * 0.25);
        p.drawPixmap(rr, m_games[i].cover.transformed(QTransform().scale(1, -1)),
                     QRectF(0, 0, m_games[i].cover.width(), m_games[i].cover.height() * 0.25));
        p.setOpacity(1.0);
    }
}
void CoverFlow::keyPressEvent(QKeyEvent* e) {
    int n = m_games.size();
    switch (e->key()) {
    case Qt::Key_Left:  if (n) m_target = qMax((qreal)0, floor(m_target + 0.5) - 1); break;
    case Qt::Key_Right: if (n) m_target = qMin((qreal)n - 1, floor(m_target + 0.5) + 1); break;
    case Qt::Key_Return: case Qt::Key_Enter: case Qt::Key_Select:
        if (n) emit launch(m_games[qBound(0, (int)floor(m_target + 0.5), n - 1)].path); break;
    case Qt::Key_Backspace: case Qt::Key_Escape: emit quitRequested(); break;   // Backspace = Keluar
    default: QWidget::keyPressEvent(e);
    }
}
void CoverFlow::mousePressEvent(QMouseEvent* e) { m_press = e->pos(); m_pressPos = m_target; m_drag = false; }
void CoverFlow::mouseMoveEvent(QMouseEvent* e) {
    int dx = e->pos().x() - m_press.x();
    if (abs(dx) > 12) m_drag = true;
    if (m_drag && !m_games.isEmpty()) {
        m_pos = m_target = qBound((qreal)0, m_pressPos - dx / (coverSize() * 0.42), (qreal)m_games.size() - 1);
        update(); }
}
void CoverFlow::mouseReleaseEvent(QMouseEvent* e) {
    if (m_games.isEmpty()) return;
    if (m_drag) { m_target = qBound((qreal)0, floor(m_target + 0.5), (qreal)m_games.size() - 1); return; }
    int cur = (int)floor(m_target + 0.5), cs = coverSize(), cx = width() / 2;
    if (qAbs(e->pos().x() - cx) < cs / 2) emit launch(m_games[cur].path);         // ketuk tengah = main
    else m_target = qBound((qreal)0, (qreal)(cur + (e->pos().x() > cx ? 1 : -1)), (qreal)m_games.size() - 1);
}
