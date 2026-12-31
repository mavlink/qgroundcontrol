#include <QtCore/QCoreApplication>

#include "GPSCorrectionManager.h"
#include "GPSManager.h"
#include "GPSReceiver.h"
#include "GPSReceiverFactGroup.h"

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    GPSManager gps;
    if (gps.receiver()->facts()->currentAccuracy()->rawUnits() != QStringLiteral("m")) {
        return 1;
    }
    auto* const corrections = gps.corrections();
    if (corrections->state() != GPSCorrectionManager::State::Inactive || !corrections->rtcmMavlink()->outputs().isEmpty()) {
        return 2;
    }
    gps.shutdown();
    return 0;
}
