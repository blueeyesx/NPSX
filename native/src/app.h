#ifndef NPSX_APP_H
#define NPSX_APP_H

#include <eikapp.h>

class CNpsxApplication : public CEikApplication
    {
private:
    CApaDocument* CreateDocumentL();
    TUid AppDllUid() const;
    };

#endif
