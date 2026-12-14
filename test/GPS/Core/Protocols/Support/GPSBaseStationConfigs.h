#pragma once

#include <chrono>

#include "GPSReceiverConfig.h"

namespace GPSTest {

inline GPSBaseStationConfig surveyInBase(double accuracyMeters, std::chrono::seconds duration)
{
    return {.mode = GPSBaseStationConfig::SurveyIn{.accuracyMeters = accuracyMeters, .duration = duration}};
}

inline GPSBaseStationConfig fixedBaseAt(double latitudeDegrees, double longitudeDegrees, double ellipsoidHeightMeters, float accuracyMeters = 0)
{
    return {.mode = GPSBaseStationConfig::Fixed{
                .position = {.latitudeDegrees = latitudeDegrees, .longitudeDegrees = longitudeDegrees, .altitudeMeters = ellipsoidHeightMeters}, .accuracyMeters = accuracyMeters}};
}

inline GPSBaseStationConfig averagingBase(std::chrono::seconds maximumDuration)
{
    return {.mode = GPSBaseStationConfig::ReceiverAveraging{.maximumDuration = maximumDuration}};
}

}  // namespace GPSTest
