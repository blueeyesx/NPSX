#include <QApplication>
#include <QStackedWidget>
#include "coverflow.h"
#include "emuwidget.h"
#include "library.h"
#ifdef SYMBIAN_BUILD
#include <QSymbianEvent>
#include <w32std.h>

// Qt 4.7 di perangkat ini hanya meneruskan 1 jari (event mouse). Event layar asli dibaca di sini,
// lengkap dengan nomor jari, lalu diteruskan ke EmuWidget. Event tetap diteruskan ke Qt (return false).
class NpsxApp : public QApplication {
public:
    NpsxApp(int& c, char** v) : QApplication(c, v) {}
    bool symbianEventFilter(const QSymbianEvent* ev) {
        if (ev && ev->type() == QSymbianEvent::WindowServerEvent) {
            const TWsEvent* we = ev->windowServerEvent();
            if (we && (we->Type() == EEventKey || we->Type() == EEventKeyDown || we->Type() == EEventKeyUp)) {
                const TKeyEvent* ke = we->Key();
                EmuWidget::nativeKey((int)we->Type(), ke ? ke->iScanCode : -1, ke ? ke->iRepeats : 0);
            }
            if (we && we->Type() == EEventPointer) {
                TPointerEvent* pe = we->Pointer();
                int num = 0;
                const TAdvancedPointerEvent* ap = pe->AdvancedPointerEvent();
                if (ap) num = ap->PointerNumber();
                int kind = -1;
                if (pe->iType == TPointerEvent::EButton1Down) kind = 0;
                else if (pe->iType == TPointerEvent::EDrag) kind = 1;
                else if (pe->iType == TPointerEvent::EButton1Up) kind = 2;
                if (kind >= 0) EmuWidget::nativePointer(num, kind, pe->iPosition.iX, pe->iPosition.iY);
            }
        }
        return false;
    }
};
#define NPSX_APP NpsxApp
#else
#define NPSX_APP QApplication
#endif

class Shell : public QStackedWidget {
    Q_OBJECT
    CoverFlow* cf; EmuWidget* emu;
public:
    Shell() {
        cf = new CoverFlow; emu = new EmuWidget; addWidget(cf); addWidget(emu);
        cf->setGames(scanLibrary(QStringList() << "E:/PS1" << "F:/PS1" << "C:/Data/PS1"));
        connect(cf, SIGNAL(launch(QString)), SLOT(play(QString)));
        connect(cf, SIGNAL(quitRequested()), qApp, SLOT(quit()));
        connect(emu, SIGNAL(exited()), SLOT(back()));
        setCurrentWidget(cf); cf->setFocus();
    }
private slots:
    void play(const QString& p) { setCurrentWidget(emu); if (!emu->start(p)) back(); }
    void back() {
        if (QWidget* g = QWidget::mouseGrabber()) g->releaseMouse();   // sisa sentuhan dari layar game jangan menahan daftar game
        setCurrentWidget(cf); cf->setFocus(); cf->activateWindow(); cf->update();
    }
};
#include "main.moc"

int main(int argc, char** argv) {
    NPSX_APP a(argc, argv);
    a.setApplicationName("NPSX"); a.setOrganizationName("NRetro");
    Shell s;
#ifdef SYMBIAN_BUILD
    s.setAttribute(Qt::WA_LockLandscapeOrientation, true);
    // Jendela utama HARUS menerima event sentuh sebelum dibuat/ditampilkan, supaya Qt mendaftarkan
    // multitouch (advanced pointers) di window server. Kalau baru diaktifkan setelah jendela tampil,
    // hanya jari pertama yang sampai (sama seperti gpSP4Cute yang memasangnya di jendela utamanya).
    s.setAttribute(Qt::WA_AcceptTouchEvents);
    s.showFullScreen();
#else
    s.resize(640, 360); s.show();
#endif
    return a.exec();
}
