#ifndef NPSX_APPUI_H
#define NPSX_APPUI_H

#include <aknappui.h>

class CNpsxView;

class CNpsxAppUi : public CAknAppUi
    {
public:
    void ConstructL();
    ~CNpsxAppUi();
private:
    void HandleCommandL(TInt aCommand);
private:
    CNpsxView* iView;
    };

#endif
