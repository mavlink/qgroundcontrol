#include "GPSReceiverReports.h"

#include <QtCore/QCoreApplication>

QString gpsConstellationName(GPSConstellation constellation)
{
    switch (constellation) {
    case GPSConstellation::GPS:
        return QCoreApplication::translate("GPSConstellation", "GPS");
    case GPSConstellation::GLONASS:
        return QCoreApplication::translate("GPSConstellation", "GLONASS");
    case GPSConstellation::Galileo:
        return QCoreApplication::translate("GPSConstellation", "Galileo");
    case GPSConstellation::BeiDou:
        return QCoreApplication::translate("GPSConstellation", "BeiDou");
    case GPSConstellation::QZSS:
        return QCoreApplication::translate("GPSConstellation", "QZSS");
    case GPSConstellation::SBAS:
        return QCoreApplication::translate("GPSConstellation", "SBAS");
    case GPSConstellation::NavIC:
        return QCoreApplication::translate("GPSConstellation", "NavIC");
    case GPSConstellation::Unknown:
        break;
    }
    return QCoreApplication::translate("GPSConstellation", "Other");
}
