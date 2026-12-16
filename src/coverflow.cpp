#include "coverflow.h"
#include <QPainter>
#include <QKeyEvent>
#include <QMouseEvent>
#include <cmath>

static bool s_scrub = false;

CoverFlow::CoverFlow(QWidget* p) : QWidget(p), m_pos(0), m_target(0), m_drag(false), m_pressPos(0) {
    connect(&m_t, SIGNAL(timeout()), SLOT(tick()));
    m_t.start(33);
}

void CoverFlow::tick() {
    qreal d = m_target - m_pos;
    if (fabs(d) < 0.01) {
        if (m_pos != m_target) {
            m_pos = m_target;
            update();
        }
        return;
    }
    m_pos += d * 0.3;
    update();
}

void CoverFlow::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    // Aktifkan smoothing penuh saat diam; matikan sementara saat digeser cepat agar ringan di ARM11
    p.setRenderHint(QPainter::SmoothPixmapTransform, !m_drag && !s_scrub);
    p.fillRect(rect(), Qt::black);

    // Tombol keluar di pojok kanan bawah: kotak bulat + ikon panah saja (tanpa tulisan)
    {
        QRect er = exitRect();
        p.setPen(QPen(QColor(255, 255, 255, 110), 1.5));
        p.setBrush(QColor(255, 255, 255, 28));
        p.drawRoundedRect(er, 10, 10);
        QRect ic = er;
        p.setPen(QPen(Qt::white, 3.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawLine(ic.center().x() - 11, ic.center().y() + 11, ic.center().x() + 11, ic.center().y() - 11);
        p.drawLine(ic.center().x() - 1,  ic.center().y() - 11, ic.center().x() + 11, ic.center().y() - 11);
        p.drawLine(ic.center().x() + 11, ic.center().y() - 11, ic.center().x() + 11, ic.center().y() + 1);
        p.setBrush(Qt::NoBrush);
    }

    if (m_games.isEmpty()) {
        p.setPen(Qt::white);
        p.drawText(rect(), Qt::AlignCenter | Qt::TextWordWrap,
            "Tidak ada game.\nTaruh .cue/.bin/.iso/.chd di E:\\PS1\\ atau C:\\Data\\PS1\\");
        return;
    }

    int idx = qBound(0, (int)floor(m_target + 0.5), m_games.size() - 1);
    int centerIdx = qBound(0, (int)floor(m_pos + 0.5), m_games.size() - 1);

    // Header 2 baris: disembunyikan sementara saat jari menggeser bilah alfabet bawah
    if (!s_scrub) {
        p.setPen(QColor(220, 220, 220));
        QFont f1("Nokia Sans S60"); f1.setPixelSize(19);
        p.setFont(f1);
        p.drawText(QRect(16, 12, width() - 32, 24), Qt::AlignHCenter | Qt::AlignVCenter, "NPSX");

        p.setPen(Qt::white);
        QFont f2("Nokia Sans S60"); f2.setPixelSize(27); f2.setBold(true);
        p.setFont(f2);
        p.drawText(QRect(16, 38, width() - 32, 36), Qt::AlignHCenter | Qt::AlignVCenter,
                   QFontMetrics(f2).elidedText(m_games[idx].title, Qt::ElideRight, width() - 32));
    }

    // Ukuran sampul utama tetap 320x320 px pada layar 640x480 Nokia E6
    int cs = qMin((int)(height() * 0.67), (int)(width() * 0.50));
    int cx = width() / 2;
    int cy = height() * 54 / 100;
    if (cy - cs / 2 < 80) cy = 80 + cs / 2;           // sampul tidak menabrak judul yang lebih besar

    // Gambar dari kartu terjauh (kiri & kanan) menuju kartu tengah
    int lo = qMax(0, centerIdx - 3), hi = qMin(m_games.size() - 1, centerIdx + 3);
    QList<int> order;
    for (int i = lo; i < centerIdx; i++) order << i;
    for (int i = hi; i > centerIdx; i--) order << i;
    order << centerIdx;

    foreach (int i, order) {
        qreal off = i - m_pos;
        qreal absOff = fabs(off);

        // Kecerahan memudar bertahap (1.00 -> 0.64 -> 0.28) dan hilang sebelum menyentuh tepi layar
        qreal op = qMax((qreal)0.0, (qreal)(1.0 - 0.36 * absOff));
        if (op <= 0.01) continue;

        // Skala menyusut bertingkat (1.00 -> 0.74 -> 0.63) agar sampul belakang tampak mundur
        qreal scale = 0.34 + 0.66 / (1.0 + 0.65 * absOff);
        qreal w = cs * scale;
        qreal h = cs * scale;

        // Jarak antar sampul lebih lega (~113 px untuk kartu ke-1, ~199 px untuk kartu ke-2)
        qreal sign = (off < 0) ? -1.0 : 1.0;
        qreal dx = cs * (0.41 * absOff) / (1.0 + 0.16 * absOff);
        qreal x = cx + sign * dx;
        QRectF r(x - w / 2.0, cy - h / 2.0, w, h);

        p.setOpacity(op);

        if (!m_games[i].cover.isNull()) {
            p.drawPixmap(r, m_games[i].cover, QRectF(m_games[i].cover.rect()));
        } else {
            // Placeholder kotak abu-abu gelap jika game belum punya cover
            p.fillRect(r, QColor(55, 58, 64));
            p.setPen(QColor(110, 115, 125));
            p.drawRect(r);
            p.drawEllipse(r.center(), w * 0.22, h * 0.22);
            p.drawEllipse(r.center(), w * 0.06, h * 0.06);
        }

        // Refleksi bawah bertingkat untuk sampul tengah & 2 sampul samping terdekat
        if (absOff <= 2.3) {
            qreal refH = h * 0.18;
            QRectF rr(r.left(), r.bottom() + 2, r.width(), refH);
            p.setOpacity(qMax((qreal)0.04, (qreal)(0.24 - 0.08 * absOff)));
            if (!m_games[i].cover.isNull()) {
                int srcH = m_games[i].cover.height();
                int stripH = qMax(1, (int)(srcH * 0.18));
                QPixmap bottomStrip = m_games[i].cover.copy(0, srcH - stripH, m_games[i].cover.width(), stripH);
                QPixmap mirrored = bottomStrip.transformed(QTransform().scale(1, -1));
                p.drawPixmap(rr, mirrored, QRectF(mirrored.rect()));
            } else {
                p.fillRect(rr, QColor(45, 48, 54));
            }
        }
        p.setOpacity(1.0);
    }

    // Pop-up kotak gelap + huruf alfabet besar saat menggeser bilah bawah
    if (s_scrub) {
        int box = (int)(cs * 0.54);
        QRect boxRect(cx - box / 2, cy - box / 2, box, box);
        p.setOpacity(0.78);
        p.fillRect(boxRect, QColor(32, 34, 38));
        p.setOpacity(1.0);

        QString trimmed = m_games[idx].title.trimmed();
        QChar first = trimmed.isEmpty() ? QChar('#') : trimmed.at(0).toUpper();
        if (!first.isLetter()) first = QChar('#');

        QFont fAlpha("Nokia Sans S60");
        fAlpha.setPixelSize((int)(box * 0.72));
        fAlpha.setBold(true);
        p.setFont(fAlpha);
        p.setPen(Qt::white);
        p.drawText(boxRect, Qt::AlignCenter, QString(first));
    }

    // Bilah kapsul (pill scrubber) di bagian bawah tengah layar
    int pillW = 52, pillH = 9;
    int trackW = 160;
    qreal ratio = (m_games.size() > 1) ? (m_pos / (m_games.size() - 1)) : 0.5;
    int pillX = (width() - trackW) / 2 + (int)((trackW - pillW) * qBound((qreal)0.0, ratio, (qreal)1.0));
    int pillY = height() - 16;

    p.setOpacity(s_scrub ? 0.90 : 0.55);
    p.setPen(QPen(s_scrub ? Qt::white : QColor(180, 200, 220), 1));
    p.setBrush(s_scrub ? QColor(175, 195, 215) : QColor(110, 135, 160));
    p.drawRoundedRect(QRect(pillX, pillY, pillW, pillH), 4, 4);
    p.setOpacity(1.0);
}

void CoverFlow::keyPressEvent(QKeyEvent* e) {
    int n = m_games.size();
    switch (e->key()) {
    case Qt::Key_Left:
        if (n) m_target = qMax((qreal)0, (qreal)(floor(m_target + 0.5) - 1));
        break;
    case Qt::Key_Right:
        if (n) m_target = qMin((qreal)n - 1, (qreal)(floor(m_target + 0.5) + 1));
        break;
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Select:
        if (n) emit launch(m_games[qBound(0, (int)floor(m_target + 0.5), n - 1)].path);
        break;
    case Qt::Key_Backspace:
    case Qt::Key_Escape:
        emit quitRequested();
        break;
    default:
        QWidget::keyPressEvent(e);
    }
}

void CoverFlow::mousePressEvent(QMouseEvent* e) {
    m_press = e->pos();
    m_pressPos = m_target;
    m_drag = false;

    // Deteksi sentuhan pada area bilah gulir cepat di bagian bawah tengah
    int touchW = 240;
    QRect scrubZone((width() - touchW) / 2, height() - 36, touchW, 36);
    if (!m_games.isEmpty() && scrubZone.contains(e->pos())) {
        s_scrub = true;
        int trackW = 160;
        qreal ratio = (qreal)(e->pos().x() - (width() - trackW) / 2) / (qreal)trackW;
        m_pos = m_target = qBound((qreal)0, (qreal)(ratio * (m_games.size() - 1)), (qreal)m_games.size() - 1);
        update();
    }
}

void CoverFlow::mouseMoveEvent(QMouseEvent* e) {
    if (s_scrub && !m_games.isEmpty()) {
        int trackW = 160;
        qreal ratio = (qreal)(e->pos().x() - (width() - trackW) / 2) / (qreal)trackW;
        m_pos = m_target = qBound((qreal)0, (qreal)(ratio * (m_games.size() - 1)), (qreal)m_games.size() - 1);
        update();
        return;
    }

    int dx = e->pos().x() - m_press.x();
    if (abs(dx) > 12) m_drag = true;
    if (m_drag && !m_games.isEmpty()) {
        int cs = qMin((int)(height() * 0.67), (int)(width() * 0.50));
        m_pos = m_target = qBound((qreal)0, (qreal)(m_pressPos - dx / (cs * 0.41)), (qreal)m_games.size() - 1);
        update();
    }
}

void CoverFlow::mouseReleaseEvent(QMouseEvent* e) {
    if (s_scrub) {
        s_scrub = false;
        if (!m_games.isEmpty())
            m_target = qBound((qreal)0, (qreal)floor(m_target + 0.5), (qreal)m_games.size() - 1);
        update();
        return;
    }

    // Sentuh tombol Keluar di pojok kanan bawah untuk keluar aplikasi
    if (exitRect().adjusted(-8, -8, 8, 8).contains(e->pos()) && !m_drag) {
        emit quitRequested();
        return;
    }
    if (m_games.isEmpty()) return;
    if (m_drag) {
        m_target = qBound((qreal)0, (qreal)floor(m_target + 0.5), (qreal)m_games.size() - 1);
        return;
    }
    int cur = (int)floor(m_target + 0.5);
    int cs = qMin((int)(height() * 0.67), (int)(width() * 0.50));
    int cx = width() / 2;

    if (qAbs(e->pos().x() - cx) < cs / 2)
        emit launch(m_games[cur].path); // ketuk sampul tengah = jalankan game
    else
        m_target = qBound((qreal)0, (qreal)(cur + (e->pos().x() > cx ? 1 : -1)), (qreal)m_games.size() - 1);
}
