#include "WindowsLocationAccess.h"

#include <roapi.h>
#include <windows.security.authorization.appcapabilityaccess.h>
#include <wrl/client.h>
#include <wrl/wrappers/corewrappers.h>

bool windowsLocationDenied()
{
    using Microsoft::WRL::ComPtr;
    using Microsoft::WRL::Wrappers::HStringReference;
    namespace Access = ABI::Windows::Security::Authorization::AppCapabilityAccess;

    ComPtr<Access::IAppCapabilityStatics> statics;
    ComPtr<Access::IAppCapability> location;
    Access::AppCapabilityAccessStatus status{};
    // Windows 10 before version 1903 has no such check.
    if (FAILED(RoGetActivationFactory(HStringReference(RuntimeClass_Windows_Security_Authorization_AppCapabilityAccess_AppCapability).Get(), IID_PPV_ARGS(&statics))) ||
        FAILED(statics->Create(HStringReference(L"location").Get(), &location)) || FAILED(location->CheckAccess(&status))) {
        return false;
    }
    return status == Access::AppCapabilityAccessStatus_DeniedBySystem || status == Access::AppCapabilityAccessStatus_DeniedByUser;
}
