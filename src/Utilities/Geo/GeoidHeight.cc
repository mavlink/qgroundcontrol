#include "GeoidHeight.h"

#include <exception>
#include <memory>

#include <GeographicLib/Geoid.hpp>

#include <QtCore/QFile>
#include <QtCore/QTemporaryDir>
#include <QtPositioning/QGeoCoordinate>

#include "GeographicLibData.h"
#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(GeoidHeightLog, "Utilities.Geo.GeoidHeight")

namespace {

std::unique_ptr<const GeographicLib::Geoid> loadGeoid()
{
    const auto directory = unpackGeographicLibData({QStringLiteral(":/geoid/egm96-15.pgm")});
    if (!directory) {
        return nullptr;
    }
    try {
        // Thread safe also means that it reads the whole file now, which is gone afterwards.
        constexpr bool cubic = true;
        constexpr bool threadSafe = true;
        return std::make_unique<const GeographicLib::Geoid>("egm96-15", QFile::encodeName(directory->path()).toStdString(), cubic, threadSafe);
    } catch (const std::exception& error) {
        qCWarning(GeoidHeightLog) << "Cannot load the geoid:" << error.what();
        return nullptr;
    }
}

}  // namespace

std::optional<double> geoidHeight(const QGeoCoordinate& coordinate)
{
    static const std::unique_ptr<const GeographicLib::Geoid> geoid = loadGeoid();
    if (!geoid || !coordinate.isValid()) {
        return std::nullopt;
    }
    return (*geoid)(coordinate.latitude(), coordinate.longitude());
}
