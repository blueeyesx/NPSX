#include "appview.h"
#include <eikenv.h>
#include <gdi.h>
#include <aknutils.h>

CNpsxView* CNpsxView::NewL(const TRect& aRect)
    {
    CNpsxView* self = new(ELeave) CNpsxView;
    CleanupStack::PushL(self);
    self->ConstructL(aRect);
    CleanupStack::Pop(self);
    return self;
    }

void CNpsxView::ConstructL(const TRect& aRect)
    {
    CreateWindowL();
    SetRect(aRect);
    ActivateL();
    }

CNpsxView::~CNpsxView()
    {
    }

void CNpsxView::Draw(const TRect&) const
    {
    CWindowGc& gc = SystemGc();
    TRect r = Rect();
    gc.SetBrushStyle(CGraphicsContext::ESolidBrush);
    gc.SetBrushColor(KRgbBlack);
    gc.Clear(r);

    const CFont* font = CEikonEnv::Static()->TitleFont();
    if (font)
        {
        gc.UseFont(font);
        gc.SetPenColor(KRgbWhite);
        gc.DrawText(_L("NPSX"), TPoint(r.iTl.iX + 12, r.iTl.iY + 28));
        gc.DiscardFont();
        }

    gc.SetPenColor(TRgb(170, 190, 215));
    gc.SetBrushColor(TRgb(35, 43, 56));
    TRect cover(r.iTl.iX + r.Width()/4, r.iTl.iY + r.Height()/4,
                r.iTl.iX + (r.Width()*3)/4, r.iTl.iY + (r.Height()*3)/4);
    gc.DrawRect(cover);
    gc.SetPenColor(KRgbWhite);
    gc.DrawText(_L("Native S60v3 frontend"),
                TPoint(cover.iTl.iX + 8, cover.iBr.iY - 12));
    gc.DrawText(_L("Game library port pending"),
                TPoint(r.iTl.iX + 12, r.iBr.iY - 18));
    }

void CNpsxView::HandlePointerEventL(const TPointerEvent& aEvent)
    {
    if (aEvent.iType == TPointerEvent::EButton1Down)
        DrawNow();
    }

TKeyResponse CNpsxView::OfferKeyEventL(const TKeyEvent&, TEventCode)
    {
    return EKeyWasNotConsumed;
    }
