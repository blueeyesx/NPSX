#include "appui.h"
#include "appview.h"
#include <eikenv.h>
#include <eikapp.h>
#include <avkon.hrh>

void CNpsxAppUi::ConstructL()
    {
    BaseConstructL();
    iView = CNpsxView::NewL(ClientRect());
    AddToStackL(iView);
    }

CNpsxAppUi::~CNpsxAppUi()
    {
    if (iView)
        {
        RemoveFromStack(iView);
        delete iView;
        }
    }

void CNpsxAppUi::HandleCommandL(TInt aCommand)
    {
    if (aCommand == EAknSoftkeyExit || aCommand == EEikCmdExit)
        {
        Exit();
        }
    else
        {
        CAknAppUi::HandleCommandL(aCommand);
        }
    }
