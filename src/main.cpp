#include <QApplication>
#include <QStackedWidget>
#include <QMessageBox>
#include <QKeyEvent>
#include <QEvent>

#ifdef Q_OS_SYMBIAN
#include <eikenv.h>
#include <coemain.h>
#include <w32std.h>
#endif

#include "coverflow.h"
#include "emuwidget.h"
#include "core.h"

class MainWindow : public QStackedWidget {
public:
    MainWindow(QWidget* parent = 0) : QStackedWidget(parent) {
        setAttribute(Qt::WA_OpaquePaintEvent, true);
        setAttribute(Qt::WA_NoSystemBackground, true);
        setAutoFillBackground(false);
        setWindowFlags(Qt::Window | Qt::FramelessWindowHint);
        setStyleSheet("QStackedWidget { background-color: #000000; }");

        m_coverFlow = new CoverFlow(this);
        m_emuWidget = new EmuWidget(this);

        addWidget(m_coverFlow);
        addWidget(m_emuWidget);
        setCurrentWidget(m_coverFlow);

        connect(m_coverFlow, SIGNAL(gameSelected(QString)), this, SLOT(launchGame(QString)));
        connect(m_emuWidget, SIGNAL(exitToMenu()), this, SLOT(returnToMenu()));
    }

    void forceSymbianFullScreen() {
        setWindowState((windowState() & ~Qt::WindowMinimized) | Qt::WindowFullScreen);
        showFullScreen();
        raise();
        activateWindow();
#ifdef Q_OS_SYMBIAN
        if (winId()) {
            RWindow* rw = static_cast<RWindow*>(winId()->DrawableWindow());
            if (rw) {
                rw->SetExtent(TPoint(0, 0), TSize(640, 480));
                rw->SetNonFading(ETrue);
            }
        }
#endif
    }

protected:
    void showEvent(QShowEvent* e) {
        QStackedWidget::showEvent(e);
        forceSymbianFullScreen();
    }

    void changeEvent(QEvent* e) {
        QStackedWidget::changeEvent(e);
        if (e->type() == QEvent::ActivationChange && isActiveWindow()) {
            forceSymbianFullScreen();
        }
    }

    void paintEvent(QPaintEvent*) {
        QPainter p(this);
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.fillRect(rect(), Qt::black);
    }

private slots:
    void launchGame(const QString& romPath) {
        setCurrentWidget(m_emuWidget);
        forceSymbianFullScreen();
        if (!m_emuWidget->start(romPath)) {
            setCurrentWidget(m_coverFlow);
            forceSymbianFullScreen();
            QMessageBox::warning(this, "NPSX", "Gagal memuat ROM/ISO game.");
            forceSymbianFullScreen();
        }
    }

    void returnToMenu() {
        setCurrentWidget(m_coverFlow);
        m_coverFlow->setFocus();
        forceSymbianFullScreen();
    }

private:
    CoverFlow* m_coverFlow;
    EmuWidget* m_emuWidget;
};

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName("NPSX");
    app.setOrganizationName("NRetro");

    MainWindow w;
    w.setGeometry(0, 0, 640, 480);
    w.forceSymbianFullScreen();

    return app.exec();
}
