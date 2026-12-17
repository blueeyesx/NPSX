#include "dsa.h"
#include <QImage>
#include <QWidget>
#ifdef SYMBIAN_BUILD
#include <e32base.h>
#include <w32std.h>
#include <coemain.h>
#include <coecntrl.h>
#include <fbs.h>
#include <bitstd.h>
#include <bitdev.h>

class DsaImpl : public MDirectScreenAccess {
public:
    CDirectScreenAccess* dsa; CFbsBitmap* bmp; QImage img; bool ready;
    DsaImpl() : dsa(0), bmp(0), ready(false) {}
    ~DsaImpl() { if (dsa) { dsa->Cancel(); delete dsa; } delete bmp; }
    void startL() {
        dsa->StartL();
        dsa->Gc()->SetClippingRegion(dsa->DrawingRegion());
        ready = true;
    }
    void Restart(RDirectScreenAccess::TTerminationReasons) { TRAPD(err, startL()); if (err) ready = false; }
    void AbortNow(RDirectScreenAccess::TTerminationReasons) { ready = false; }
    void createL(CCoeControl* c, const TSize& size) {
        CCoeEnv* env = CCoeEnv::Static();
        bmp = new (ELeave) CFbsBitmap;
        User::LeaveIfError(bmp->Create(size, EColor16MU));
        dsa = CDirectScreenAccess::NewL(env->WsSession(), *env->ScreenDevice(),
                                        *static_cast<RWindow*>(c->DrawableWindow()), *this);
        startL();
    }
};

Dsa::Dsa() : d(0) {}
Dsa::~Dsa() { close(); }
bool Dsa::open(QWidget* w) {
    close();
    CCoeControl* c = w->window()->effectiveWinId();
    if (!c) return false;
    d = new DsaImpl;
    TRAPD(err, d->createL(c, TSize(w->width(), w->height())));
    if (err) close();
    return d != 0;
}
void Dsa::close() { delete d; d = 0; }
QImage* Dsa::begin() {
    if (!d || !d->ready) return 0;
    TSize s = d->bmp->SizeInPixels();
    d->bmp->LockHeap(ETrue);
    d->img = QImage(reinterpret_cast<uchar*>(d->bmp->DataAddress()), s.iWidth, s.iHeight,
                    CFbsBitmap::ScanLineLength(s.iWidth, EColor16MU), QImage::Format_RGB32);
    return &d->img;
}
void Dsa::end() {
    d->bmp->UnlockHeap(ETrue);
    if (!d->ready) return;
    d->dsa->Gc()->BitBlt(TPoint(0, 0), d->bmp);
    d->dsa->ScreenDevice()->Update();
    CCoeEnv::Static()->WsSession().Flush();
}
#else
Dsa::Dsa() : d(0) {}
Dsa::~Dsa() {}
bool Dsa::open(QWidget*) { return false; }
void Dsa::close() {}
QImage* Dsa::begin() { return 0; }
void Dsa::end() {}
#endif
