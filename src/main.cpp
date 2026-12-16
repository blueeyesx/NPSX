#include <QApplication>
#include <QStackedWidget>
#include "coverflow.h"
#include "emuwidget.h"
#include "library.h"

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
    QApplication a(argc, argv);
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
