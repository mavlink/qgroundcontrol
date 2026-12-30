#include "AppMessages.h"

#include <optional>
#include <utility>

namespace {

std::optional<QGC::AppMessageHandler> s_handler;

}  // namespace

namespace QGC {

void showAppMessage(const QString& message, const QString& title)
{
    if (s_handler) {
        s_handler->appMessage(message, title);
    }
}

void showCriticalVehicleMessage(const QString& message)
{
    if (s_handler) {
        s_handler->criticalVehicleMessage(message);
    }
}

void showRebootAppMessage(const QString& message, const QString& title)
{
    if (s_handler) {
        s_handler->rebootAppMessage(message, title);
    }
}

void reportMissingParameter(int componentId, const QString& name)
{
    if (s_handler) {
        s_handler->missingParameter(componentId, name);
    }
}

void setAppMessageHandler(AppMessageHandler handler)
{
    s_handler = std::move(handler);
}

void clearAppMessageHandler()
{
    s_handler.reset();
}

}  // namespace QGC
