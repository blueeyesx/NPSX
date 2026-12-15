#include "emuwidget.h"
#include "core.h"
#include <QPainter>
#include <QKeyEvent>
#include <QTouchEvent>
#include <QMouseEvent>

EmuWidget::EmuWidget(QWidget* p) : QWidget(p), m_next(0), m_showPad(true) {
#ifdef SYMBIAN_BUILD
    m_showPad = false; // Default bersih penuh 4:3 di Nokia E6; ketuk [PAD] di bawah untuk memunculkan
#endif
    setAttribute(Qt::WA_AcceptTouchEvents);
    setFocusPolicy(Qt::StrongFocus);
    connect(&m_t, SIGNAL(timeout()), SLOT(frame()));
}

bool EmuWidget::start(const QString& path) {
    bool ok = Core::get().load(path, "E:/PS1/bios", "E:/PS1/saves");   // taruh scph*.bin di E:\PS1\bios[span_0](start_span)[span_0](end_span)
    if (!ok) return false;
    m_clock.start();
    m_next = 0;
    m_t.start(5);
    setFocus();
    layoutButtons();
    return true;
}

void EmuWidget::stop() {
    m_t.stop();
    Core::get().unload();
}

void EmuWidget::frame() {              // pacing sederhana: jalankan frame saat waktunya[span_1](start_span)[span_1](end_span)
    qint64 now = m_clock.elapsed();
    if (now < m_next) return;
    Core::get().runFrame();
    m_next += (qint64)(1000.0 / Core::get().fps());
    if (now - m_next > 100) m_next = now;     // jangan mengejar ketertinggalan[span_2](start_span)[span_2](end_span)
    update();
}

void EmuWidget::layoutButtons() {
    m_btns.clear();
    int W = width(), H = height();
    // Skala H/8 (60x60 px di layar 640x480) agar ringkas dan tidak menutupi layar 4:3
    int s = H / 8;
    int pad = 8;
    int dx = pad + s * 3 / 2, dy = H - pad - s * 3 / 2;   // D-pad kiri bawah[span_3](start_span)[span_3](end_span)
    Btn b;
    #define ADD(x,y,w,h,i,l) b.r=QRect(x,y,w,h); b.id=i; b.label=l; m_btns<<b;
    ADD(dx - s*3/2, dy - s/2,   s, s, RETRO_DEVICE_ID_JOYPAD_LEFT,  "<")
    ADD(dx + s/2,   dy - s/2,   s, s, RETRO_DEVICE_ID_JOYPAD_RIGHT, ">")
    ADD(dx - s/2,   dy - s*3/2, s, s, RETRO_DEVICE_ID_JOYPAD_UP,    "^")
    ADD(dx - s/2,   dy + s/2,   s, s, RETRO_DEVICE_ID_JOYPAD_DOWN,  "v")

    int fx = W - pad - s * 3 / 2, fy = dy;                // tombol aksi kanan bawah[span_4](start_span)[span_4](end_span)
    ADD(fx - s*3/2, fy - s/2,   s, s, RETRO_DEVICE_ID_JOYPAD_Y, "[]")
    ADD(fx + s/2,   fy - s/2,   s, s, RETRO_DEVICE_ID_JOYPAD_A, "O")
    ADD(fx - s/2,   fy - s*3/2, s, s, RETRO_DEVICE_ID_JOYPAD_X, "/\\")
    ADD(fx - s/2,   fy + s/2,   s, s, RETRO_DEVICE_ID_JOYPAD_B, "X")

    // Tombol bahu L1/L2 dan R1/R2 di tengah vertikal layar, menempel di pinggir kiri & kanan
    int bw = s * 6 / 5, bh = s * 2 / 3;
    int ly = H / 2 - bh - 4;
    ADD(pad,          ly,          bw, bh, RETRO_DEVICE_ID_JOYPAD_L,  "L1")
    ADD(pad,          ly + bh + 4, bw, bh, RETRO_DEVICE_ID_JOYPAD_L2, "L2")
    ADD(W - bw - pad, ly,          bw, bh, RETRO_DEVICE_ID_JOYPAD_R,  "R1")
    ADD(W - bw - pad, ly + bh + 4, bw, bh, RETRO_DEVICE_ID_JOYPAD_R2, "R2")

    // Tombol SEL dan START di bawah tengah, mengapit tombol [PAD] di tengahnya
    int pw = s * 9 / 10;
    int gap = 6;
    int by = H - bh - pad;
    ADD(W / 2 - pw / 2 - gap - bw, by, bw, bh, RETRO_DEVICE_ID_JOYPAD_SELECT, "SEL")
    ADD(W / 2 + pw / 2 + gap,      by, bw, bh, RETRO_DEVICE_ID_JOYPAD_START,  "START")
    #undef ADD
}

void EmuWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), Qt::black);
    const QImage& f = Core::get().frame();
    if (!f.isNull()) {                                    // skala ke layar, pertahankan rasio 4:3[span_5](start_span)[span_5](end_span)
        QSize sz = f.size();
        sz.scale(size(), Qt::KeepAspectRatio);
        QRect r(QPoint((width() - sz.width()) / 2, (height() - sz.height()) / 2), sz);
        p.drawImage(r, f);
    }

    QFont fBtn("Nokia Sans S60", 9, QFont::Bold);
    p.setFont(fBtn);

    if (m_showPad) {
        p.setOpacity(0.26);
        p.setPen(Qt::white);
        foreach (const Btn& b, m_btns) {
            p.drawRoundedRect(b.r, 8, 8);
            p.drawText(b.r, Qt::AlignCenter, b.label);
        }
    }

    // Tombol sentuh [PAD] di tengah bawah di antara SEL dan START
    int s = height() / 8;
    int pad = 8;
    int bh = s * 2 / 3;
    int pw = s * 9 / 10;
    QRect toggleRect(width() / 2 - pw / 2, height() - bh - pad, pw, bh);
    p.setOpacity(m_showPad ? 0.35 : 0.22);
    p.setPen(Qt::white);
    p.drawRoundedRect(toggleRect, 8, 8);
    p.drawText(toggleRect, Qt::AlignCenter, "PAD");
    p.setOpacity(1.0);
}

void EmuWidget::applyTouch(const QList<QPoint>& pts) {
    if (!m_showPad) return;
    foreach (const Btn& b, m_btns) {
        bool down = false;
        foreach (const QPoint& pt, pts)
            if (b.r.adjusted(-6, -6, 6, 6).contains(pt)) down = true;
        Core::get().setButton(b.id, down);
    }
}

bool EmuWidget::event(QEvent* e) {
    if (e->type() == QEvent::MouseButtonPress) {
        QMouseEvent* me = static_cast<QMouseEvent*>(e);
        int s = height() / 8;
        int pad = 8;
        int bh = s * 2 / 3;
        int pw = s * 9 / 10;
        QRect toggleHit(width() / 2 - pw / 2 - 4, height() - bh - pad - 4, pw + 8, bh + 8);
        if (toggleHit.contains(me->pos())) {
            m_showPad = !m_showPad;
            if (!m_showPad) {
                for (unsigned id = 0; id < 16; ++id) Core::get().setButton(id, false);
            }
            update();
            return true;
        }
    }
    if (e->type() == QEvent::TouchBegin || e->type() == QEvent::TouchUpdate || e->type() == QEvent::TouchEnd) {
        QTouchEvent* t = static_cast<QTouchEvent*>(e);
        QList<QPoint> pts;
        foreach (const QTouchEvent::TouchPoint& tp, t->touchPoints())
            if (tp.state() != Qt::TouchPointReleased) pts << tp.pos().toPoint();
        applyTouch(pts);
        return true;                                      // multitouch: dpad + tombol bersamaan[span_6](start_span)[span_6](end_span)
    }
    if (e->type() == QEvent::Resize) layoutButtons();
    return QWidget::event(e);
}

unsigned EmuWidget::keyToId(int k) const {
    switch (k) {
    // D-Pad fisik 5 arah
    case Qt::Key_Up:    return RETRO_DEVICE_ID_JOYPAD_UP;
    case Qt::Key_Down:  return RETRO_DEVICE_ID_JOYPAD_DOWN;
    case Qt::Key_Left:  return RETRO_DEVICE_ID_JOYPAD_LEFT;
    case Qt::Key_Right: return RETRO_DEVICE_ID_JOYPAD_RIGHT;

    // Tombol aksi kanan QWERTY Nokia E6 (O, P, K, L) + tombol tengah D-Pad
    case Qt::Key_Return: case Qt::Key_Enter: case Qt::Key_Select:
    case Qt::Key_L: case Qt::Key_Z: return RETRO_DEVICE_ID_JOYPAD_B; // X (Silang)[span_7](start_span)[span_7](end_span)
    case Qt::Key_P: case Qt::Key_X: return RETRO_DEVICE_ID_JOYPAD_A; // O (Bulat)[span_8](start_span)[span_8](end_span)
    case Qt::Key_K: case Qt::Key_A: return RETRO_DEVICE_ID_JOYPAD_Y; // [] (Kotak)[span_9](start_span)[span_9](end_span)
    case Qt::Key_O: case Qt::Key_S: return RETRO_DEVICE_ID_JOYPAD_X; // /\ (Segitiga)[span_10](start_span)[span_10](end_span)

    // Bahu L1/L2/R1/R2 (U, J, I, M di sisi kanan E6 + Q, 1, W, 2 desktop)
    case Qt::Key_U: case Qt::Key_Q: return RETRO_DEVICE_ID_JOYPAD_L;  // L1[span_11](start_span)[span_11](end_span)
    case Qt::Key_J: case Qt::Key_1: return RETRO_DEVICE_ID_JOYPAD_L2; // L2[span_12](start_span)[span_12](end_span)
    case Qt::Key_I: case Qt::Key_W: return RETRO_DEVICE_ID_JOYPAD_R;  // R1[span_13](start_span)[span_13](end_span)
    case Qt::Key_M: case Qt::Key_2: return RETRO_DEVICE_ID_JOYPAD_R2; // R2[span_14](start_span)[span_14](end_span)

    // Start & Select
    case Qt::Key_Space: return RETRO_DEVICE_ID_JOYPAD_START;
    case Qt::Key_Shift: case Qt::Key_Control: case Qt::Key_N:
        return RETRO_DEVICE_ID_JOYPAD_SELECT;
    }
    return 99;
}

void EmuWidget::keyPressEvent(QKeyEvent* e) {
    if (e->key() == Qt::Key_Backspace || e->key() == Qt::Key_Escape) {
        stop();
        emit exited();
        return;
    }
    if (e->key() == Qt::Key_Tab || e->key() == Qt::Key_H) {
        m_showPad = !m_showPad;
        if (!m_showPad) {
            for (unsigned id = 0; id < 16; ++id) Core::get().setButton(id, false);
        }
        update();
        return;
    }
    unsigned id = keyToId(e->key());
    if (id < 16 && !e->isAutoRepeat()) Core::get().setButton(id, true);
}

void EmuWidget::keyReleaseEvent(QKeyEvent* e) {
    unsigned id = keyToId(e->key());
    if (id < 16 && !e->isAutoRepeat()) Core::get().setButton(id, false);
}
