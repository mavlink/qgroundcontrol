#include "AppMessages.h"

int main()
{
    // Without a handler the messages go nowhere
    QGC::showAppMessage(QStringLiteral("dropped"));

    QString shown;
    QGC::setAppMessageHandler({
        .appMessage = [&](const QString& message, const QString& title) { shown += title + message; },
        .criticalVehicleMessage = [&](const QString& message) { shown += message; },
        .rebootAppMessage = [&](const QString& message, const QString& title) { shown += title + message; },
    });
    QGC::showAppMessage(QStringLiteral("a"), QStringLiteral("1"));
    QGC::showCriticalVehicleMessage(QStringLiteral("b"));
    QGC::showRebootAppMessage(QStringLiteral("c"), QStringLiteral("2"));

    QGC::clearAppMessageHandler();
    QGC::showCriticalVehicleMessage(QStringLiteral("dropped"));
    return shown == QStringLiteral("1ab2c") ? 0 : 1;
}
