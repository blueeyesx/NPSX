#include "emuwidget.h"
#include "core.h"
#include <QPainter>
#include <QKeyEvent>
#include <QTouchEvent>
#include <QMouseEvent>
#include <QSettings>
#include <QFile>
#include <QKeySequence>
#include <QStringList>

// id item menu
enum {
    MI_RESUME = 0, MI_SAVE, MI_LOAD, MI_SLOT, MI_SETTINGS, MI_KEYS, MI_EXIT,             // halaman 0
    MI_VOL, MI_LIGHT, MI_BLEND, MI_BOOT, MI_SKIP, MI_VIEW, MI_PAD, MI_BACK,             // halaman 1
    MI_KEYRESET,                                                                        // halaman 2
    MI_KEY0 = 100                                                                       // 100..113 = aksi tombol
};

// Aksi yang bisa di-mapping ke tombol fisik
struct Act { const char* name; unsigned id; };
static const int NACT = 14;
static const Act ACTS[NACT] = {
    { "Atas",     RETRO_DEVICE_ID_JOYPAD_UP },
    { "Bawah",    RETRO_DEVICE_ID_JOYPAD_DOWN },
    { "Kiri",     RETRO_DEVICE_ID_JOYPAD_LEFT },
    { "Kanan",    RETRO_DEVICE_ID_JOYPAD_RIGHT },
    { "X Silang", RETRO_DEVICE_ID_JOYPAD_B },
    { "O Bulat",  RETRO_DEVICE_ID_JOYPAD_A },
    { "Kotak",    RETRO_DEVICE_ID_JOYPAD_Y },
    { "Segitiga", RETRO_DEVICE_ID_JOYPAD_X },
    { "L1",       RETRO_DEVICE_ID_JOYPAD_L },
    { "L2",       RETRO_DEVICE_ID_JOYPAD_L2 },
    { "R1",       RETRO_DEVICE_ID_JOYPAD_R },
    { "R2",       RETRO_DEVICE_ID_JOYPAD_R2 },
    { "Select",   RETRO_DEVICE_ID_JOYPAD_SELECT },
    { "Start",    RETRO_DEVICE_ID_JOYPAD_START }
};

// Tombol bawaan (Nokia E6 QWERTY + D-pad)
struct DefKey { int key; unsigned id; };
static const DefKey DEFKEYS[] = {
    { Qt::Key_Up, RETRO_DEVICE_ID_JOYPAD_UP }, { Qt::Key_Down, RETRO_DEVICE_ID_JOYPAD_DOWN },
    { Qt::Key_Left, RETRO_DEVICE_ID_JOYPAD_LEFT }, { Qt::Key_Right, RETRO_DEVICE_ID_JOYPAD_RIGHT },
    { Qt::Key_Return, RETRO_DEVICE_ID_JOYPAD_B }, { Qt::Key_Enter, RETRO_DEVICE_ID_JOYPAD_B },
    { Qt::Key_Select, RETRO_DEVICE_ID_JOYPAD_B }, { Qt::Key_L, RETRO_DEVICE_ID_JOYPAD_B },
    { Qt::Key_Z, RETRO_DEVICE_ID_JOYPAD_B },
    { Qt::Key_P, RETRO_DEVICE_ID_JOYPAD_A }, { Qt::Key_X, RETRO_DEVICE_ID_JOYPAD_A },
    { Qt::Key_K, RETRO_DEVICE_ID_JOYPAD_Y }, { Qt::Key_A, RETRO_DEVICE_ID_JOYPAD_Y },
    { Qt::Key_O, RETRO_DEVICE_ID_JOYPAD_X }, { Qt::Key_S, RETRO_DEVICE_ID_JOYPAD_X },
    { Qt::Key_U, RETRO_DEVICE_ID_JOYPAD_L }, { Qt::Key_Q, RETRO_DEVICE_ID_JOYPAD_L },
    { Qt::Key_J, RETRO_DEVICE_ID_JOYPAD_L2 }, { Qt::Key_1, RETRO_DEVICE_ID_JOYPAD_L2 },
    { Qt::Key_I, RETRO_DEVICE_ID_JOYPAD_R }, { Qt::Key_W, RETRO_DEVICE_ID_JOYPAD_R },
    { Qt::Key_M, RETRO_DEVICE_ID_JOYPAD_R2 }, { Qt::Key_2, RETRO_DEVICE_ID_JOYPAD_R2 },
    { Qt::Key_Space, RETRO_DEVICE_ID_JOYPAD_START },
    { Qt::Key_Shift, RETRO_DEVICE_ID_JOYPAD_SELECT }, { Qt::Key_Control, RETRO_DEVICE_ID_JOYPAD_SELECT },
    { Qt::Key_N, RETRO_DEVICE_ID_JOYPAD_SELECT }
};
static const int NDEFKEYS = sizeof(DEFKEYS) / sizeof(DEFKEYS[0]);

static QString keyName(int k) {
    switch (k) {
    case Qt::Key_Up: return "Atas";   case Qt::Key_Down: return "Bawah";
    case Qt::Key_Left: return "Kiri"; case Qt::Key_Right: return "Kanan";
    case Qt::Key_Return: case Qt::Key_Enter: return "Enter";
    case Qt::Key_Select: return "Tengah"; case Qt::Key_Space: return "Spasi";
    case Qt::Key_Shift: return "Shift"; case Qt::Key_Control: return "Ctrl";
    case Qt::Key_Tab: return "Tab";
    }
    QString s = QKeySequence(k).toString();
    if (s.isEmpty()) s = "#" + QString::number(k, 16);
    return s;
}

EmuWidget::EmuWidget(QWidget* p) : QWidget(p), m_next(0), m_showPad(true), m_menuOpen(false),
    m_touchSeen(false), m_sel(0), m_page(0), m_waitAct(-1), m_light(true), m_blend(false),
    m_bootlogo(true), m_skip(0), m_slot(1), m_view(0), m_vol(100), m_lastFc(0) {
    setAttribute(Qt::WA_AcceptTouchEvents);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setFocusPolicy(Qt::StrongFocus);
    connect(&m_t, SIGNAL(timeout()), SLOT(frame()));
    loadSettings();
    loadKeys();
}

void EmuWidget::loadSettings() {
    QSettings s("NRetro", "NPSX");
    m_light    = s.value("light", true).toBool();      // pencahayaan: wajib ON agar warna rumput benar
    m_blend    = s.value("blend", false).toBool();
    m_bootlogo = s.value("bootlogo", true).toBool();
    m_skip     = s.value("skip", 0).toInt();
    m_showPad  = s.value("pad", true).toBool();
    m_slot     = s.value("slot", 1).toInt();
    m_view     = s.value("view", 0).toInt();
    m_vol      = s.value("vol", 100).toInt();
    if (m_skip < 0 || m_skip > 4) m_skip = 0;
    if (m_slot < 1 || m_slot > 5) m_slot = 1;
    if (m_view < 0 || m_view > 1) m_view = 0;
    if (m_vol < 0) m_vol = 0;
    if (m_vol > 100) m_vol = 100;
}

void EmuWidget::saveSettings() {
    QSettings s("NRetro", "NPSX");
    s.setValue("light", m_light); s.setValue("blend", m_blend);
    s.setValue("bootlogo", m_bootlogo); s.setValue("skip", m_skip);
    s.setValue("pad", m_showPad); s.setValue("slot", m_slot); s.setValue("view", m_view);
    s.setValue("vol", m_vol);
    s.sync();
}

void EmuWidget::applySettings() {
    Core& c = Core::get();
    c.setVolume(m_vol);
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

// ---------- mapping tombol fisik ----------
void EmuWidget::defaultKeys() {
    m_keymap.clear();
    for (int i = 0; i < NDEFKEYS; ++i) m_keymap.insert(DEFKEYS[i].key, DEFKEYS[i].id);
}

void EmuWidget::loadKeys() {
    QSettings s("NRetro", "NPSX");
    if (!s.contains("keys/ver")) { defaultKeys(); return; }
    m_keymap.clear();
    for (int i = 0; i < NACT; ++i) {
        QStringList l = s.value("keys/" + QString::number(ACTS[i].id)).toStringList();
        foreach (const QString& t, l) {
            bool ok = false; int k = t.toInt(&ok);
            if (ok && k > 0) m_keymap.insert(k, ACTS[i].id);
        }
    }
}

void EmuWidget::saveKeys() {
    QSettings s("NRetro", "NPSX");
    s.setValue("keys/ver", 1);
    for (int i = 0; i < NACT; ++i) {
        QStringList l;
        for (QMap<int, unsigned>::const_iterator it = m_keymap.constBegin(); it != m_keymap.constEnd(); ++it)
            if (it.value() == ACTS[i].id) l << QString::number(it.key());
        s.setValue("keys/" + QString::number(ACTS[i].id), l);
    }
    s.sync();
}

void EmuWidget::bindKey(int act, int key) {
    unsigned id = ACTS[act].id;
    QList<int> old;
    for (QMap<int, unsigned>::const_iterator it = m_keymap.constBegin(); it != m_keymap.constEnd(); ++it)
        if (it.value() == id) old << it.key();
    foreach (int k, old) m_keymap.remove(k);          // aksi ini hanya memakai tombol baru
    m_keymap.remove(key);                             // lepas dari aksi lain bila sebelumnya dipakai
    m_keymap.insert(key, id);
    saveKeys();
}

QString EmuWidget::keysText(unsigned id) const {
    QStringList names;
    for (QMap<int, unsigned>::const_iterator it = m_keymap.constBegin(); it != m_keymap.constEnd(); ++it)
        if (it.value() == id) names << keyName(it.key());
    return names.isEmpty() ? QString("-") : names.join("/");
}

unsigned EmuWidget::keyToId(int k) const {
    QMap<int, unsigned>::const_iterator it = m_keymap.constFind(k);
    return it == m_keymap.constEnd() ? 99 : it.value();
}

// ---------- jalannya emulasi ----------
bool EmuWidget::start(const QString& path) {
    loadSettings();
    applySettings();
    m_menuOpen = false; m_touchSeen = false; m_page = 0; m_waitAct = -1;
    bool ok = Core::get().load(path, "E:/PS1/bios", "E:/PS1/saves");   // taruh scph*.bin di E:\PS1\bios
    if (!ok) return false;
    m_clock.start();
    m_next = 0;
    m_lastFc = Core::get().frameCount();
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
    quint32 fc = Core::get().frameCount();    // gambar ulang hanya jika ada frame baru (hemat CPU)
    if (fc != m_lastFc) { m_lastFc = fc; update(); }
}

QRect EmuWidget::menuBtnRect() const {          // kanan, sedikit di bawah pojok atas
    int s = height() / 8;
    int w = s * 3 / 2, h = s * 2 / 3 + 6;
    return QRect(width() - 8 - w, 40, w, h);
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

    int bw = s * 6 / 5, bh = s * 2 / 3;
    int ly = H / 2 - bh - 4;
    ADD(pad,          ly,          bw, bh, RETRO_DEVICE_ID_JOYPAD_L,  "L1")
    ADD(pad,          ly + bh + 4, bw, bh, RETRO_DEVICE_ID_JOYPAD_L2, "L2")
    ADD(W - bw - pad, ly,          bw, bh, RETRO_DEVICE_ID_JOYPAD_R,  "R1")
    ADD(W - bw - pad, ly + bh + 4, bw, bh, RETRO_DEVICE_ID_JOYPAD_R2, "R2")

    int pw = s * 9 / 10;
    int gap = 6;
    int by = H - bh - pad;
    ADD(W / 2 - pw / 2 - gap - bw, by, bw, bh, RETRO_DEVICE_ID_JOYPAD_SELECT, "SEL")
    ADD(W / 2 + pw / 2 + gap,      by, bw, bh, RETRO_DEVICE_ID_JOYPAD_START,  "START")
    #undef ADD
}

// ---------- menu ----------
QString EmuWidget::pageTitle() const {
    if (m_page == 1) return "Pengaturan";
    if (m_page == 2) return "Atur tombol fisik";
    return "Menu";
}

void EmuWidget::layoutMenu() {
    m_items.clear();
    QList<int> ids;
    if (m_page == 0) {
        ids << MI_RESUME << MI_SAVE << MI_LOAD << MI_SLOT << MI_SETTINGS << MI_KEYS << MI_EXIT;
    } else if (m_page == 1) {
        ids << MI_VOL << MI_LIGHT << MI_BLEND << MI_BOOT << MI_SKIP << MI_VIEW << MI_PAD << MI_BACK;
    } else {
        for (int i = 0; i < NACT; ++i) ids << (MI_KEY0 + i);
        ids << MI_KEYRESET << MI_BACK;
    }
    int W = width(), H = height();
    int n = ids.size();
    int cols = (m_page == 2) ? 2 : 1;
    int rows = (n + cols - 1) / cols;
    int rh = qMin(H / (rows + 2), 46);
    int total = rh * rows;
    int pw = W * 9 / 10;
    int x = (W - pw) / 2;
    int y0 = (H - total - 56) / 2 + 30;
    int colW = (pw - 16) / cols;
    for (int i = 0; i < n; ++i) {
        int col = i / rows, row = i % rows;
        Item it; it.id = ids[i];
        it.r = QRect(x + 8 + col * colW, y0 + row * rh, colW - (cols > 1 ? 4 : 0), rh - 4);
        m_items << it;
    }
    if (m_sel >= n) m_sel = 0;
}

QString EmuWidget::itemText(int id) const {
    if (id >= MI_KEY0 && id < MI_KEY0 + NACT) {
        int a = id - MI_KEY0;
        if (m_waitAct == a) return QString(ACTS[a].name) + ": tekan tombol...";
        return QString(ACTS[a].name) + ": " + keysText(ACTS[a].id);
    }
    switch (id) {
    case MI_RESUME: return "Lanjutkan game";
    case MI_SAVE:   return QString("Simpan state (slot ") + QString::number(m_slot) + ")";
    case MI_LOAD:   return QString("Muat state (slot ") + QString::number(m_slot) + ")" +
                           (QFile::exists(Core::get().statePath(m_slot)) ? "" : " - kosong");
    case MI_SLOT:   return QString("Slot state: ") + QString::number(m_slot);
    case MI_SETTINGS: return "Pengaturan  >";
    case MI_KEYS:   return "Atur tombol fisik  >";
    case MI_EXIT:   return "Keluar ke daftar game";
    case MI_VOL:    return QString("Volume: ") + QString::number(m_vol) + "%";
    case MI_LIGHT:  return QString("Pencahayaan warna: ") + (m_light ? "ON" : "OFF");
    case MI_BLEND:  return QString("Transparansi (blending): ") + (m_blend ? "ON" : "OFF");
    case MI_BOOT:   return QString("Logo BIOS*: ") + (m_bootlogo ? "ON" : "OFF");
    case MI_SKIP: {
        const char* n[5] = { "Auto", "Mati", "1", "2", "3" };
        return QString("Frameskip: ") + n[m_skip]; }
    case MI_VIEW:   return QString("Tampilan: ") + (m_view == 0 ? "Penuh 4:3" : "Asli 1:1 (cepat)");
    case MI_PAD:    return QString("Tombol layar: ") + (m_showPad ? "ON" : "OFF");
    case MI_BACK:   return "<  Kembali";
    case MI_KEYRESET: return "Kembalikan default";
    }
    return QString();
}

void EmuWidget::openMenu() {
    if (m_menuOpen) return;
    m_menuOpen = true; m_msg.clear(); m_waitAct = -1;
    m_t.stop();
    releaseAll();
    goPage(0, 0);
}

void EmuWidget::closeMenu() {
    if (!m_menuOpen) return;
    m_menuOpen = false; m_msg.clear(); m_waitAct = -1;
    saveSettings();
    m_next = m_clock.elapsed();
    m_t.start(5);
    update();
}

void EmuWidget::goPage(int page, int sel) {
    m_page = page; m_sel = sel; m_waitAct = -1; m_msg.clear();
    layoutMenu();
    update();
}

void EmuWidget::togglePad() {
    m_showPad = !m_showPad;
    if (!m_showPad) releaseAll();
    saveSettings();
    update();
}

void EmuWidget::activate(int id) {
    if (id >= MI_KEY0 && id < MI_KEY0 + NACT) {            // mulai menunggu tombol fisik
        m_waitAct = id - MI_KEY0; m_msg.clear();
        update(); return;
    }
    switch (id) {
    case MI_RESUME: closeMenu(); return;
    case MI_SAVE:
        m_msg = Core::get().saveState(m_slot) ? QString("State disimpan di slot ") + QString::number(m_slot)
                                              : QString("Gagal menyimpan state");
        update(); return;
    case MI_LOAD:
        if (Core::get().loadState(m_slot)) { closeMenu(); }
        else m_msg = QString("Slot ") + QString::number(m_slot) + " kosong / gagal dimuat";
        update(); return;
    case MI_SLOT:   m_slot = m_slot % 5 + 1; m_msg.clear(); break;
    case MI_SETTINGS: goPage(1, 0); return;
    case MI_KEYS:   goPage(2, 0); return;
    case MI_BACK:   goPage(0, m_page == 1 ? 4 : 5); return;
    case MI_KEYRESET:
        defaultKeys(); saveKeys();
        m_msg = "Tombol dikembalikan ke default";
        update(); return;
    case MI_VOL:    m_vol += 10; if (m_vol > 100) m_vol = 0; break;
    case MI_VIEW:   m_view = 1 - m_view; break;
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
    if (m_waitAct >= 0) { m_hit.start(); m_waitAct = -1; update(); return; }   // ketuk = batal
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_items[i].r.contains(pos)) { m_hit.start(); m_sel = i; activate(m_items[i].id); return; }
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

QRect EmuWidget::targetRect(const QImage& f) const {
    QSize sz = f.size();
    if (m_view == 0 || sz.width() > width() || sz.height() > height())
        sz.scale(size(), Qt::KeepAspectRatio);              // penuh 4:3
    return QRect(QPoint((width() - sz.width()) / 2, (height() - sz.height()) / 2), sz);
}

void EmuWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    const QImage& f = Core::get().frame();
    if (f.isNull()) {
        p.fillRect(rect(), Qt::black);
    } else {
        QRect r = targetRect(f);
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

    // Tombol [PAD] di tengah bawah, tombol [MENU] di kanan (selalu terlihat)
    p.setPen(Qt::white);
    p.setOpacity(m_showPad ? 0.35 : 0.22);
    p.drawRoundedRect(padBtnRect(), 8, 8);
    p.drawText(padBtnRect(), Qt::AlignCenter, "PAD");
    p.setOpacity(0.5);
    p.drawRoundedRect(menuBtnRect(), 8, 8);
    p.drawText(menuBtnRect(), Qt::AlignCenter, "MENU");
    p.setOpacity(1.0);

    if (m_menuOpen && !m_items.isEmpty()) {
        p.fillRect(rect(), QColor(0, 0, 0, 170));
        QFont fm("Nokia Sans S60", 10, QFont::Bold);
        p.setFont(fm);
        QRect panel = m_items.first().r.united(m_items.last().r).adjusted(-8, -32, 8, 26);
        p.setPen(QColor(120, 120, 130));
        p.setBrush(QColor(28, 30, 38));
        p.drawRoundedRect(panel, 10, 10);
        p.setPen(QColor(200, 210, 255));
        p.drawText(QRect(panel.left(), panel.top() + 2, panel.width(), 26), Qt::AlignCenter, pageTitle());
        QFontMetrics fmt(fm);
        for (int i = 0; i < m_items.size(); ++i) {
            const Item& it = m_items[i];
            bool sel = (i == m_sel);
            bool waiting = (it.id >= MI_KEY0 && it.id - MI_KEY0 == m_waitAct);
            p.setPen(sel ? QColor(255, 255, 255) : QColor(70, 72, 84));
            p.setBrush(waiting ? QColor(150, 90, 40) : (sel ? QColor(60, 90, 170) : QColor(44, 46, 58)));
            p.drawRoundedRect(it.r, 8, 8);
            p.setPen(Qt::white);
            QRect tr = it.r.adjusted(12, 0, -8, 0);
            p.drawText(tr, Qt::AlignVCenter | Qt::AlignLeft, fmt.elidedText(itemText(it.id), Qt::ElideRight, tr.width()));
        }
        QFont fs("Nokia Sans S60", 8);
        p.setFont(fs);
        p.setPen(QColor(170, 170, 180));
        QString note = m_msg;
        if (note.isEmpty()) {
            if (m_waitAct >= 0) note = QString("Tekan tombol untuk ") + ACTS[m_waitAct].name + " (ketuk layar = batal)";
            else if (m_page == 1) note = "*berlaku saat game dimuat ulang";
            else if (m_page == 2) note = "Pilih aksi, lalu tekan tombol fisik";
        }
        QRect nr(panel.left() + 10, panel.bottom() - 22, panel.width() - 20, 18);
        p.drawText(nr, Qt::AlignVCenter | Qt::AlignLeft, note);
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

void EmuWidget::keyPressEvent(QKeyEvent* e) {
    int k = e->key();
    bool reserved = (k == Qt::Key_Backspace || k == Qt::Key_Escape || k == Qt::Key_Menu);

    if (m_menuOpen) {
        if (e->isAutoRepeat()) return;
        if (m_waitAct >= 0) {                              // menangkap tombol fisik untuk mapping
            if (reserved) { m_waitAct = -1; m_msg = "Dibatalkan"; }
            else if (k > 0) {
                int a = m_waitAct;
                bindKey(a, k);
                m_waitAct = -1;
                m_msg = QString(ACTS[a].name) + " = " + keyName(k);
            }
            update();
            return;
        }
        int n = m_items.size();
        int id = (m_sel >= 0 && m_sel < n) ? m_items[m_sel].id : -1;
        if (k == Qt::Key_Up)        m_sel = (m_sel + n - 1) % n;
        else if (k == Qt::Key_Down) m_sel = (m_sel + 1) % n;
        else if (k == Qt::Key_Left || k == Qt::Key_Right) {
            if (m_page == 2) {                             // 2 kolom: pindah kolom
                int rows = (n + 1) / 2;
                m_sel = (m_sel + rows) % (rows * 2);
                if (m_sel >= n) m_sel = n - 1;
            } else if (id == MI_VOL) {                     // geser volume per 10%
                m_vol = qBound(0, m_vol + (k == Qt::Key_Right ? 10 : -10), 100);
                applySettings(); saveSettings();
            }
        }
        else if (k == Qt::Key_Return || k == Qt::Key_Enter || k == Qt::Key_Select) { if (id >= 0) activate(id); }
        else if (reserved) { if (m_page != 0) goPage(0, m_page == 1 ? 4 : 5); else closeMenu(); }
        update();
        return;
    }

    if (reserved) { openMenu(); return; }                  // jeda + menu (berisi Keluar)
    unsigned id = keyToId(k);
    if (id < 16) { if (!e->isAutoRepeat()) Core::get().setButton(id, true); return; }
    if (k == Qt::Key_Tab || k == Qt::Key_H) togglePad();
}

void EmuWidget::keyReleaseEvent(QKeyEvent* e) {
    unsigned id = keyToId(e->key());
    if (id < 16 && !e->isAutoRepeat()) Core::get().setButton(id, false);
}
