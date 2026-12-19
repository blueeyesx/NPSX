#include "app.h"
#include "document.h"

TUid CNpsxApplication::AppDllUid() const
    {
    return TUid::Uid(0xE6A7C921);
    }

CApaDocument* CNpsxApplication::CreateDocumentL()
    {
    return CNpsxDocument::NewL(*this);
    }
