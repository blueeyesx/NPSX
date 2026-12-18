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
    void back() { setCurrentWidget(cf); cf->setFocus(); }
};
#include "main.moc"

int main(int argc, char** argv) {
    NPSX_APP a(argc, argv);
    a.setApplicationName("NPSX"); a.setOrganizationName("NRetro");
    Shell s;
#ifdef SYMBIAN_BUILD
    s.setAttribute(Qt::WA_LockLandscapeOrientation, true);
    s.showFullScreen();
#else
    s.resize(640, 360); s.show();
#endif
    return a.exec();
}
