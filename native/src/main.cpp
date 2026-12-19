#include <eikstart.h>
#include "app.h"

LOCAL_C CApaApplication* NewApplication()
    {
    return new CNpsxApplication;
    }

GLDEF_C TInt E32Main()
    {
    return EikStart::RunApplication(NewApplication);
    }
