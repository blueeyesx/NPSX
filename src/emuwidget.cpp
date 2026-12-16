#include "emuwidget.h"
#include "core.h"
#include <QPainter>
#include <QKeyEvent>
#include <QTouchEvent>
#include <QMouseEvent>
#include <QSettings>

enum { MI_RESUME = 0, MI_LIGHT, MI_BLEND, MI_BOOT, MI_SKIP, MI_PAD, MI_EXIT, MI_COUNT };

EmuWidget::EmuWidget(QWidget* p) : QWidget(p), m_next(0), m_showPad(true), m_menuOpen(false),
    m_touchSeen(false), m_sel(0), m_light(true), m_blend(false), m_bootlogo(true), m_skip(0) {
    setAttribute(Qt::WA_AcceptTouchEvents);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setFocusPolicy(Qt::StrongFocus);
    connect(&m_t, SIGNAL(timeout()), SLOT(frame()));
    loadSettings();
}

void EmuWidget::loadSettings() {
    QSettings s("NRetro", "NPSX");
    m_light    = s.value("light", true).toBool();      // pencahayaan: wajib ON agar warna rumput benar
    m_blend    = s.value("blend", false).toBool();
    m_bootlogo = s.value("bootlogo", true).toBool();
    m_skip     = s.value("skip", 0).toInt();
    m_showPad  = s.value("pad", true).toBool();
    if (m_skip < 0 || m_skip > 4) m_skip = 0;
}

void EmuWidget::saveSettings() {
    QSettings s("NRetro", "NPSX");
    s.setValue("light", m_light); s.setValue("blend", m_blend);
    s.setValue("bootlogo", m_bootlogo); s.setValue("skip", m_skip);
    s.setValue("pad", m_showPad);
    s.sync();
}

void EmuWidget::applySettings() {
    Core& c = Core::get();
    c.setVar("pcsx_rearmed_gpu_unai_lighting", m_light ? "enabled" : "disabled");
    c.setVar("pcsx_rearmed_gpu_unai_blending", m_blend ? "enabled" : "disabled");
    c.setVar("pcsx_rearmed_show_bios_bootlogo", m_bootlogo ? "enabled" : "disabled");
    switch (m_skip) {
    case 0: c.setVar("pcsx_rearmed_frameskip_type", "auto"); break;
    case 1: c.setVar("pcsx_rearmed_frameskip_type", "disabled"); break;
    default:
        c.setVar("pcsx_rearmed_frameskip_type", "fixed_interval");
        c.setVar("pcsx_rearmed_frameskip_interval", m_skip == 2 ? "1" : (m_skip == 3 ? "2" : "3"));
        break;
    }
}

bool EmuWidget::start(const QString& path) {
    loadSettings();
    applySettings();
    m_menuOpen = false; m_touchSeen = false;
    bool ok = Core::get().load(path, "E:/PS1/bios", "E:/PS1/saves");   // taruh scph*.bin di E:\PS1\bios
    if (!ok) return false;
    m_clock.start();
    m_next = 0;
    m_t.start(5);
    setFocus();
    layoutButtons(); layoutMenu();
    return true;
}

void EmuWidget::stop() {
    m_t.stop();
    m_menuOpen = false;
    releaseAll();
    Core::get().unload();
}

void EmuWidget::releaseAll() {
    for (unsigned id = 0; id < 16; ++id) Core::get().setButton(id, false);
}

void EmuWidget::frame() {              // pacing sederhana: jalankan frame saat waktunya
    qint64 now = m_clock.elapsed();
    if (now < m_next) return;
    Core::get().runFrame();
    m_next += (qint64)(1000.0 / Core::get().fps());
    if (now - m_next > 100) m_next = now;     // jangan mengejar ketertinggalan
    update();
}

QRect EmuWidget::menuBtnRect() const {          // pojok kanan atas
    int s = height() / 8;
    int w = s * 3 / 2, h = s * 2 / 3 + 6;
    return QRect(width() - 8 - w, 8, w, h);
}

QRect EmuWidget::padBtnRect() const {           // tengah bawah, di antara SEL dan START
    int s = height() / 8;
    int bh = s * 2 / 3, pw = s * 9 / 10;
    return QRect(width() / 2 - pw / 2, height() - bh - 8, pw, bh);
}

void EmuWidget::layoutButtons() {
    m_btns.clear();
    int W = width(), H = height();
    int s = H / 8;
    int pad = 8;
    int dx = pad + s * 3 / 2, dy = H - pad - s * 3 / 2;   // D-pad kiri bawah
    Btn b;
    #define ADD(x,y,w,h,i,l) b.r=QRect(x,y,w,h); b.id=i; b.label=l; m_btns<<b;
    ADD(dx - s*3/2, dy - s/2,   s, s, RETRO_DEVICE_ID_JOYPAD_LEFT,  "<")
    ADD(dx + s/2,   dy - s/2,   s, s, RETRO_DEVICE_ID_JOYPAD_RIGHT, ">")
    ADD(dx - s/2,   dy - s*3/2, s, s, RETRO_DEVICE_ID_JOYPAD_UP,    "^")
    ADD(dx - s/2,   dy + s/2,   s, s, RETRO_DEVICE_ID_JOYPAD_DOWN,  "v")

    int fx = W - pad - s * 3 / 2, fy = dy;                // tombol aksi kanan bawah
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

    // Tombol SEL dan START di bawah tengah, mengapit tombol [PAD]
    int pw = s * 9 / 10;
    int gap = 6;
    int by = H - bh - pad;
    ADD(W / 2 - pw / 2 - gap - bw, by, bw, bh, RETRO_DEVICE_ID_JOYPAD_SELECT, "SEL")
    ADD(W / 2 + pw / 2 + gap,      by, bw, bh, RETRO_DEVICE_ID_JOYPAD_START,  "START")
    #undef ADD
}

void EmuWidget::layoutMenu() {
    m_items.clear();
    int W = width(), H = height();
    int rh = qMin(H / 9, 52);
    int total = rh * MI_COUNT;
    int pw = W * 9 / 10;
    int x = (W - pw) / 2;
    int y = (H - total - 22) / 2;
    for (int i = 0; i < MI_COUNT; ++i) {
        Item it; it.id = i; it.r = QRect(x + 8, y + i * rh, pw - 16, rh - 4);
        m_items << it;
    }
}

QString EmuWidget::itemText(int id) const {
    switch (id) {
    case MI_RESUME: return "Lanjutkan game";
    case MI_LIGHT:  return QString("Pencahayaan warna: ") + (m_light ? "ON" : "OFF");
    case MI_BLEND:  return QString("Transparansi (blending): ") + (m_blend ? "ON" : "OFF");
    case MI_BOOT:   return QString("Logo BIOS*: ") + (m_bootlogo ? "ON" : "OFF");
    case MI_SKIP: {
        const char* n[5] = { "Auto", "Mati", "1", "2", "3" };
        return QString("Frameskip: ") + n[m_skip]; }
    case MI_PAD:    return QString("Tombol layar: ") + (m_showPad ? "ON" : "OFF");
    case MI_EXIT:   return "Keluar ke daftar game";
    }
    return QString();
}

void EmuWidget::openMenu() {
    if (m_menuOpen) return;
    m_menuOpen = true; m_sel = 0;
    m_t.stop();
    releaseAll();
    layoutMenu();
    update();
}

void EmuWidget::closeMenu() {
    if (!m_menuOpen) return;
    m_menuOpen = false;
    saveSettings();
    m_next = m_clock.elapsed();
    m_t.start(5);
    update();
}

void EmuWidget::togglePad() {
    m_showPad = !m_showPad;
    if (!m_showPad) releaseAll();
    saveSettings();
    update();
}

void EmuWidget::activate(int id) {
    switch (id) {
    case MI_RESUME: closeMenu(); return;
    case MI_LIGHT:  m_light = !m_light; break;
    case MI_BLEND:  m_blend = !m_blend; break;
    case MI_BOOT:   m_bootlogo = !m_bootlogo; break;
    case MI_SKIP:   m_skip = (m_skip + 1) % 5; break;
    case MI_PAD:    m_showPad = !m_showPad; break;
    case MI_EXIT:   saveSettings(); stop(); emit exited(); return;
    }
    applySettings();
    saveSettings();
    update();
}

void EmuWidget::menuTap(const QPoint& pos) {
    if (m_hit.isValid() && m_hit.elapsed() < 250) return;     // cegah ganda (mouse + touch)
    foreach (const Item& it, m_items) {
        if (it.r.contains(pos)) { m_hit.start(); m_sel = it.id; activate(it.id); return; }
    }
}

bool EmuWidget::hitUtility(const QPoint& pos) {
    bool inMenu = menuBtnRect().adjusted(-8, -8, 8, 8).contains(pos);
    bool inPad  = padBtnRect().adjusted(-4, -4, 4, 4).contains(pos);
    if (!inMenu && !inPad) return false;
    if (m_hit.isValid() && m_hit.elapsed() < 300) return true;
    m_hit.start();
    if (inMenu) openMenu(); else togglePad();
    return true;
}

void EmuWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    const QImage& f = Core::get().frame();
    if (f.isNull()) {
        p.fillRect(rect(), Qt::black);
    } else {                                              // skala ke layar, pertahankan rasio 4:3
        QSize sz = f.size();
        sz.scale(size(), Qt::KeepAspectRatio);
        QRect r(QPoint((width() - sz.width()) / 2, (height() - sz.height()) / 2), sz);
        if (r.left() > 0) {                               // isi hanya pinggir hitam (lebih ringan)
            p.fillRect(0, 0, r.left(), height(), Qt::black);
            p.fillRect(r.right() + 1, 0, width() - r.right() - 1, height(), Qt::black);
        }
        if (r.top() > 0) {
            p.fillRect(0, 0, width(), r.top(), Qt::black);
            p.fillRect(0, r.bottom() + 1, width(), height() - r.bottom() - 1, Qt::black);
        }
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.drawImage(r, f);
        p.setCompositionMode(QPainter::CompositionMode_SourceOver);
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

    // Tombol [PAD] di tengah bawah, tombol [MENU] di kanan atas (selalu terlihat)
    p.setPen(Qt::white);
    p.setOpacity(m_showPad ? 0.35 : 0.22);
    p.drawRoundedRect(padBtnRect(), 8, 8);
    p.drawText(padBtnRect(), Qt::AlignCenter, "PAD");
    p.setOpacity(0.5);
    p.drawRoundedRect(menuBtnRect(), 8, 8);
    p.drawText(menuBtnRect(), Qt::AlignCenter, "MENU");
    p.setOpacity(1.0);

    if (m_menuOpen) {
        p.fillRect(rect(), QColor(0, 0, 0, 170));
        QFont fm("Nokia Sans S60", 10, QFont::Bold);
        p.setFont(fm);
        QRect panel = m_items.first().r.united(m_items.last().r).adjusted(-8, -6, 8, 24);
        p.setPen(QColor(120, 120, 130));
        p.setBrush(QColor(28, 30, 38));
        p.drawRoundedRect(panel, 10, 10);
        foreach (const Item& it, m_items) {
            bool sel = (it.id == m_sel);
            p.setPen(sel ? QColor(255, 255, 255) : QColor(70, 72, 84));
            p.setBrush(sel ? QColor(60, 90, 170) : QColor(44, 46, 58));
            p.drawRoundedRect(it.r, 8, 8);
            p.setPen(Qt::white);
            p.drawText(it.r.adjusted(14, 0, -8, 0), Qt::AlignVCenter | Qt::AlignLeft, itemText(it.id));
        }
        QFont fs("Nokia Sans S60", 8);
        p.setFont(fs);
        p.setPen(QColor(170, 170, 180));
        QRect note(panel.left() + 10, panel.bottom() - 22, panel.width() - 20, 18);
        p.drawText(note, Qt::AlignVCenter | Qt::AlignLeft, "*berlaku saat game dimuat ulang");
    }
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
    QEvent::Type t = e->type();

    // --- Sentuhan lewat event mouse (selalu dikirim Symbian untuk satu jari) ---
    if (t == QEvent::MouseButtonPress || t == QEvent::MouseMove || t == QEvent::MouseButtonRelease) {
        QMouseEvent* me = static_cast<QMouseEvent*>(e);
        if (m_menuOpen) {
            if (t == QEvent::MouseButtonPress) menuTap(me->pos());
            return true;
        }
        if (t == QEvent::MouseButtonPress && hitUtility(me->pos())) return true;
        if (!m_touchSeen) {                                // jika tidak ada event touch, pakai mouse
            QList<QPoint> pts;
            if (t != QEvent::MouseButtonRelease) pts << me->pos();
            applyTouch(pts);
            return true;
        }
    }

    // --- Multitouch (bila tersedia): D-pad + tombol aksi bersamaan ---
    if (t == QEvent::TouchBegin || t == QEvent::TouchUpdate || t == QEvent::TouchEnd) {
        m_touchSeen = true;
        QTouchEvent* te = static_cast<QTouchEvent*>(e);
        if (m_menuOpen) {
            if (t == QEvent::TouchBegin && !te->touchPoints().isEmpty())
                menuTap(te->touchPoints().first().pos().toPoint());
            return true;
        }
        if (t == QEvent::TouchBegin && !te->touchPoints().isEmpty() &&
            hitUtility(te->touchPoints().first().pos().toPoint())) return true;
        QList<QPoint> pts;
        foreach (const QTouchEvent::TouchPoint& tp, te->touchPoints())
            if (tp.state() != Qt::TouchPointReleased) pts << tp.pos().toPoint();
        applyTouch(pts);
        return true;
    }
    if (t == QEvent::Resize) { layoutButtons(); layoutMenu(); }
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
    case Qt::Key_L: case Qt::Key_Z: return RETRO_DEVICE_ID_JOYPAD_B; // X (Silang)
    case Qt::Key_P: case Qt::Key_X: return RETRO_DEVICE_ID_JOYPAD_A; // O (Bulat)
    case Qt::Key_K: case Qt::Key_A: return RETRO_DEVICE_ID_JOYPAD_Y; // [] (Kotak)
    case Qt::Key_O: case Qt::Key_S: return RETRO_DEVICE_ID_JOYPAD_X; // /\ (Segitiga)

    // Bahu L1/L2/R1/R2
    case Qt::Key_U: case Qt::Key_Q: return RETRO_DEVICE_ID_JOYPAD_L;  // L1
    case Qt::Key_J: case Qt::Key_1: return RETRO_DEVICE_ID_JOYPAD_L2; // L2
    case Qt::Key_I: case Qt::Key_W: return RETRO_DEVICE_ID_JOYPAD_R;  // R1
    case Qt::Key_M: case Qt::Key_2: return RETRO_DEVICE_ID_JOYPAD_R2; // R2

    // Start & Select
    case Qt::Key_Space: return RETRO_DEVICE_ID_JOYPAD_START;
    case Qt::Key_Shift: case Qt::Key_Control: case Qt::Key_N:
        return RETRO_DEVICE_ID_JOYPAD_SELECT;
    }
    return 99;
}

void EmuWidget::keyPressEvent(QKeyEvent* e) {
    int k = e->key();
    if (m_menuOpen) {                                      // navigasi menu dengan tombol fisik
        if (k == Qt::Key_Up)        m_sel = (m_sel + MI_COUNT - 1) % MI_COUNT;
        else if (k == Qt::Key_Down) m_sel = (m_sel + 1) % MI_COUNT;
        else if (k == Qt::Key_Return || k == Qt::Key_Enter || k == Qt::Key_Select) activate(m_sel);
        else if (k == Qt::Key_Backspace || k == Qt::Key_Escape || k == Qt::Key_Menu) closeMenu();
        update();
        return;
    }
    if (k == Qt::Key_Backspace || k == Qt::Key_Escape || k == Qt::Key_Menu) {
        openMenu();                                        // jeda + menu (berisi Keluar)
        return;
    }
    if (k == Qt::Key_Tab || k == Qt::Key_H) { togglePad(); return; }
    unsigned id = keyToId(k);
    if (id < 16 && !e->isAutoRepeat()) Core::get().setButton(id, true);
}

void EmuWidget::keyReleaseEvent(QKeyEvent* e) {
    unsigned id = keyToId(e->key());
    if (id < 16 && !e->isAutoRepeat()) Core::get().setButton(id, false);
}
