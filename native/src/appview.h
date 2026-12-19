#ifndef NPSX_APPVIEW_H
#define NPSX_APPVIEW_H

#include <coecntrl.h>

class CNpsxView : public CCoeControl
    {
public:
    static CNpsxView* NewL(const TRect& aRect);
    ~CNpsxView();
private:
    void ConstructL(const TRect& aRect);
    void Draw(const TRect& aRect) const;
    void HandlePointerEventL(const TPointerEvent& aEvent);
    TKeyResponse OfferKeyEventL(const TKeyEvent& aKeyEvent, TEventCode aType);
    };

#endif
