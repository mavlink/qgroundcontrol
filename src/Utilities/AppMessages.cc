#include "AppMessages.h"

#include <QtCore/QString>

#include "QGCApplication.h"

namespace QGC {

void showAppMessage(const QString& message, const QString& title)
{
    if (auto* const app = qgcApp()) {
        app->showAppMessage(message, title);
    }
}

void showCriticalVehicleMessage(const QString& message)
{
    if (auto* const app = qgcApp()) {
        app->showCriticalVehicleMessage(message);
    }
}

void showRebootAppMessage(const QString& message, const QString& title)
{
    if (auto* const app = qgcApp()) {
        app->showRebootAppMessage(message, title);
    }
}

#ifdef QGC_UNITTEST_BUILD
namespace {

bool s_runningUnitTests = false;

}  // namespace

bool runningUnitTests()
{
    return s_runningUnitTests;
}

void setRunningUnitTests()
{
    s_runningUnitTests = true;
}
#endif

}  // namespace QGC
