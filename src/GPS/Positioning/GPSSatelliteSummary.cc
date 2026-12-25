#include "GPSSatelliteSummary.h"

#include <algorithm>

#include <QtCore/QCoreApplication>

#include "GPSReceiverReports.h"

GPSSatelliteSummary GPSSatelliteSummary::fromReport(const GPSSatelliteReport& report)
{
    GPSSatelliteSummary summary{.inView = report.inView, .used = report.used};
    // A receiver that reports no signals gives zero for each satellite.
    if (std::ranges::any_of(report.satellites, [](const GPSSatellite& satellite) { return satellite.signalDbHz > 0; })) {
        summary.strong = static_cast<int>(std::ranges::count_if(report.satellites, [](const GPSSatellite& satellite) { return satellite.signalDbHz >= MINIMUM_SIGNAL; }));
    }
    return summary;
}

QString GPSSatelliteSummary::text() const
{
    if (!inView) {
        return used ? QCoreApplication::translate("GPSSatelliteSummary", "%1 used").arg(*used) : QString();
    }
    if (*inView == 0) {
        return QCoreApplication::translate("GPSSatelliteSummary", "None in view");
    }
    if (!used) {
        return QCoreApplication::translate("GPSSatelliteSummary", "%1 in view").arg(*inView);
    }
    if (strong && *strong < SATELLITES_FOR_FIX && *used < SATELLITES_FOR_FIX) {
        return QCoreApplication::translate("GPSSatelliteSummary", "%1 used, %2 in view; weak signal").arg(*used).arg(*inView);
    }
    return QCoreApplication::translate("GPSSatelliteSummary", "%1 used, %2 in view").arg(*used).arg(*inView);
}
