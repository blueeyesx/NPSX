#include "document.h"
#include "appui.h"

CNpsxDocument::CNpsxDocument(CEikApplication& aApp)
    : CAknDocument(aApp)
    {
    }

CNpsxDocument* CNpsxDocument::NewL(CEikApplication& aApp)
    {
    CNpsxDocument* self = new(ELeave) CNpsxDocument(aApp);
    return self;
    }

CEikAppUi* CNpsxDocument::CreateAppUiL()
    {
    return new(ELeave) CNpsxAppUi;
    }
