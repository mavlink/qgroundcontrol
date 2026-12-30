#pragma once

#include <functional>

#include <QtCore/QString>

// No-ops while no handler is set.
namespace QGC {

/// Modal application message. Queued if the UI isn't ready yet.
void showAppMessage(const QString& message, const QString& title = QString());

/// Non-modal vehicle message. PreArm/preflight messages are suppressed
/// here; they're routed through the Vehicle path instead.
void showCriticalVehicleMessage(const QString& message);

/// Modal reboot-required message. Debounced within 2 minutes.
void showRebootAppMessage(const QString& message, const QString& title = QString());

/// Reports that a vehicle lacks a parameter QGC expects. Reports that arrive together share one message.
void reportMissingParameter(int componentId, const QString& name);

/// What shows the messages. Every function is required.
struct AppMessageHandler
{
    std::function<void(const QString& message, const QString& title)> appMessage;
    std::function<void(const QString& message)> criticalVehicleMessage;
    std::function<void(const QString& message, const QString& title)> rebootAppMessage;
    std::function<void(int componentId, const QString& name)> missingParameter;
};

/// The application sets its handler while it exists, before other threads show messages.
void setAppMessageHandler(AppMessageHandler handler);
void clearAppMessageHandler();

}  // namespace QGC
