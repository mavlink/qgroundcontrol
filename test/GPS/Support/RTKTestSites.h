#pragma once

#include "GPSReceiverConfig.h"
#include "RTKSettings.h"

namespace GPSTest {

inline constexpr GPSEllipsoidPosition kSurveyedPosition{.latitudeDegrees = 47.123456789, .longitudeDegrees = 8.987654321, .altitudeMeters = 512.25f};

inline RTKBaseSite sampleBaseSite(const QString& name = QStringLiteral("North field"))
{
    return {.name = name,
            .latitude = kSurveyedPosition.latitudeDegrees,
            .longitude = kSurveyedPosition.longitudeDegrees,
            .altitude = kSurveyedPosition.altitudeMeters,
            .accuracy = 0.75};
}

[[nodiscard]] inline bool fillBaseSites(RTKSettings& settings)
{
    for (qsizetype i = settings.baseSites().size(); i < RTKSettings::MaxBaseSites; ++i) {
        if (!settings.saveBaseSite(sampleBaseSite(QStringLiteral("Site %1").arg(i)))) {
            return false;
        }
    }
    return settings.baseSites().size() == RTKSettings::MaxBaseSites;
}

}  // namespace GPSTest
