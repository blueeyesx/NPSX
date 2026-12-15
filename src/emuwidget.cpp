#include "emuwidget.h"
#include "core.h"
#include <QPainter>
#include <QKeyEvent>
#include <QTouchEvent>
#include <QMouseEvent>

EmuWidget::EmuWidget(QWidget* p) : QWidget(p), m_next(0), m_showPad(true) {
    setAttribute(Qt::WA_AcceptTouchEvents); setFocusPolicy(Qt::StrongFocus);
    connect(&m_t, SIGNAL(timeout()), SLOT(frame()));
}
bool EmuWidget::start(const QString& path) {
    bool ok = Core::get().load(path, "E:/PS1/bios", "E:/PS1/saves");   // taruh scph*.bin di E:\PS1\bios
    if (!ok) return false;
    m_clock.start(); m_next = 0; m_t.start(5); setFocus(); layoutButtons(); return true;
}
void EmuWidget::stop() { m_t.stop(); Core::get().unload(); }

void EmuWidget::frame() {              // pacing sederhana: jalankan frame saat waktunya
    qint64 now = m_clock.elapsed();
    if (now < m_next) return;
    Core::get().runFrame();
    m_next += (qint64)(1000.0 / Core::get().fps());
    if (now - m_next > 100) m_next = now;     // jangan mengejar ketertinggalan
    update();
}
void EmuWidget::layoutButtons() {
    m_btns.clear(); int W = width(), H = height(), s = H / 6;
    int dx = s * 3 / 2, dy = H - s * 2;                   // D-pad kiri bawah
    Btn b;
    #define ADD(x,y,w,h,i,l) b.r=QRect(x,y,w,h); b.id=i; b.label=l; m_btns<<b;
    ADD(dx - s*3/2, dy - s/2, s, s, RETRO_DEVICE_ID_JOYPAD_LEFT, "<")
    ADD(dx + s/2,   dy - s/2, s, s, RETRO_DEVICE_ID_JOYPAD_RIGHT, ">")
    ADD(dx - s/2,   dy - s*3/2, s, s, RETRO_DEVICE_ID_JOYPAD_UP, "^")
    ADD(dx - s/2,   dy + s/2, s, s, RETRO_DEVICE_ID_JOYPAD_DOWN, "v")
    int fx = W - s * 3 / 2, fy = dy;                      // tombol aksi kanan bawah
    ADD(fx - s*3/2, fy - s/2, s, s, RETRO_DEVICE_ID_JOYPAD_Y, "[]")
    ADD(fx + s/2,   fy - s/2, s, s, RETRO_DEVICE_ID_JOYPAD_A, "O")
    ADD(fx - s/2,   fy - s*3/2, s, s, RETRO_DEVICE_ID_JOYPAD_X, "/\\")
    ADD(fx - s/2,   fy + s/2, s, s, RETRO_DEVICE_ID_JOYPAD_B, "X")
    ADD(4, 4, s*3/2, s*2/3, RETRO_DEVICE_ID_JOYPAD_L, "L1")
    ADD(4, 4 + s*3/4, s*3/2, s*2/3, RETRO_DEVICE_ID_JOYPAD_L2, "L2")
    ADD(W - s*3/2 - 4, 4, s*3/2, s*2/3, RETRO_DEVICE_ID_JOYPAD_R, "R1")
    ADD(W - s*3/2 - 4, 4 + s*3/4, s*3/2, s*2/3, RETRO_DEVICE_ID_JOYPAD_R2, "R2")
    ADD(W/2 - s*3/2 - 4, H - s*2/3 - 4, s*3/2, s*2/3, RETRO_DEVICE_ID_JOYPAD_SELECT, "SEL")
    ADD(W/2 + 4,         H - s*2/3 - 4, s*3/2, s*2/3, RETRO_DEVICE_ID_JOYPAD_START, "START")
    #undef ADD
}
void EmuWidget::paintEvent(QPaintEvent*) {
    QPainter p(this); p.fillRect(rect(), Qt::black);
    const QImage& f = Core::get().frame();
    if (!f.isNull()) {                                    // skala ke layar, pertahankan rasio 4:3
        QSize sz = f.size(); sz.scale(size(), Qt::KeepAspectRatio);
        QRect r(QPoint((width() - sz.width()) / 2, (height() - sz.height()) / 2), sz);
        p.drawImage(r, f);
    }
    if (m_showPad) {
        p.setOpacity(0.35); p.setPen(Qt::white);
        foreach (const Btn& b, m_btns) { p.drawRoundedRect(b.r, 8, 8); p.drawText(b.r, Qt::AlignCenter, b.label); }
    }
}
void EmuWidget::applyTouch(const QList<QPoint>& pts) {
    foreach (const Btn& b, m_btns) {
        bool down = false;
        foreach (const QPoint& pt, pts) if (b.r.adjusted(-6,-6,6,6).contains(pt)) down = true;
        Core::get().setButton(b.id, down);
    }
}
bool EmuWidget::event(QEvent* e) {
    if (e->type() == QEvent::TouchBegin || e->type() == QEvent::TouchUpdate || e->type() == QEvent::TouchEnd) {
        QTouchEvent* t = static_cast<QTouchEvent*>(e); QList<QPoint> pts;
        foreach (const QTouchEvent::TouchPoint& tp, t->touchPoints())
            if (tp.state() != Qt::TouchPointReleased) pts << tp.pos().toPoint();
        applyTouch(pts); return true;                     // multitouch: dpad + tombol bersamaan
    }
    if (e->type() == QEvent::Resize) layoutButtons();
    return QWidget::event(e);
}
unsigned EmuWidget::keyToId(int k) const {
    switch (k) {
    case Qt::Key_Up: return RETRO_DEVICE_ID_JOYPAD_UP;    case Qt::Key_Down: return RETRO_DEVICE_ID_JOYPAD_DOWN;
    case Qt::Key_Left: return RETRO_DEVICE_ID_JOYPAD_LEFT; case Qt::Key_Right: return RETRO_DEVICE_ID_JOYPAD_RIGHT;
    case Qt::Key_Return: case Qt::Key_Enter: case Qt::Key_Select: return RETRO_DEVICE_ID_JOYPAD_B;   // X
    case Qt::Key_Z: return RETRO_DEVICE_ID_JOYPAD_B;  case Qt::Key_X: return RETRO_DEVICE_ID_JOYPAD_A;
    case Qt::Key_A: return RETRO_DEVICE_ID_JOYPAD_Y;  case Qt::Key_S: return RETRO_DEVICE_ID_JOYPAD_X;
    case Qt::Key_Q: return RETRO_DEVICE_ID_JOYPAD_L;  case Qt::Key_W: return RETRO_DEVICE_ID_JOYPAD_R;
    case Qt::Key_1: return RETRO_DEVICE_ID_JOYPAD_L2; case Qt::Key_2: return RETRO_DEVICE_ID_JOYPAD_R2;
    case Qt::Key_Space: return RETRO_DEVICE_ID_JOYPAD_START;
    case Qt::Key_Shift: case Qt::Key_Control: return RETRO_DEVICE_ID_JOYPAD_SELECT;
    } return 99;
}
void EmuWidget::keyPressEvent(QKeyEvent* e) {
    if (e->key() == Qt::Key_Backspace || e->key() == Qt::Key_Escape) { stop(); emit exited(); return; } // Backspace = Kembali
    if (e->key() == Qt::Key_Tab) { m_showPad = !m_showPad; update(); return; }                           // sembunyikan overlay
    unsigned id = keyToId(e->key()); if (id < 16 && !e->isAutoRepeat()) Core::get().setButton(id, true);
}
void EmuWidget::keyReleaseEvent(QKeyEvent* e) {
    unsigned id = keyToId(e->key()); if (id < 16 && !e->isAutoRepeat()) Core::get().setButton(id, false);
}
