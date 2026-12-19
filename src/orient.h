#pragma once
// Orientasi layar NPSX (Menu > Video > Orientasi).
//   0 Auto, 1 Landscape, 2 Portrait, 3 Landscape Terbalik, 4 Portrait Terbalik
// Auto/Landscape/Portrait dikunci lewat platform (Qt 4.7: WA_*Orientation, S60v3: Avkon).
// Mode "Terbalik" diputar 180 derajat lewat perangkat lunak (Symbian tidak punya rotasi 180 untuk aplikasi);
// saat itu panah arah dan sentuhan ikut dibalik agar sesuai ponsel yang diputar.
#include <QPoint>
#include <QWidget>
#include <Qt>

extern int g_npsxFlip;                        // 1 = tampilan diputar 180 derajat
int  npsxLoadOrientation();                   // dari pengaturan (bawaan: Landscape)
void npsxApplyOrientation(QWidget* top, int mode);
const char* npsxOrientName(int mode);

inline QPoint npsxFlipPt(const QPoint& p, const QWidget* w) {
    return g_npsxFlip ? QPoint(w->width() - 1 - p.x(), w->height() - 1 - p.y()) : p;
}
inline int npsxFlipKey(int k) {
    if (!g_npsxFlip) return k;
    switch (k) {
    case Qt::Key_Up: return Qt::Key_Down;   case Qt::Key_Down: return Qt::Key_Up;
    case Qt::Key_Left: return Qt::Key_Right; case Qt::Key_Right: return Qt::Key_Left;
    default: return k;
    }
}
