#ifndef NPSX_DOCUMENT_H
#define NPSX_DOCUMENT_H

#include < akndoc.h >

class CNpsxDocument : public CAknDocument
    {
public:
    static CNpsxDocument* NewL(CEikApplication& aApp);
private:
    explicit CNpsxDocument(CEikApplication& aApp);
    CEikAppUi* CreateAppUiL();
    };

#endif
