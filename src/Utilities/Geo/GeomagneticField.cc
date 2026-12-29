#include "GeomagneticField.h"

#include <cmath>
#include <exception>
#include <memory>

#include <GeographicLib/MagneticModel.hpp>

#include <QtCore/QDateTime>
#include <QtCore/QFile>
#include <QtCore/QTemporaryDir>
#include <QtCore/QtMath>
#include <QtPositioning/QGeoCoordinate>

#include "GeographicLibData.h"
#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(GeomagneticFieldLog, "Utilities.Geo.GeomagneticField")

namespace {

/// Valid from 2025 to 2030. https://geographiclib.sourceforge.io/C++/doc/magnetic.html offers its successors.
constexpr QLatin1StringView kModelName("wmm2025");

/// The model's blackout zone.
constexpr double kMinimumHorizontalFieldNanotesla = 2000.;

/// A disturbance of this fraction of the horizontal field turns a compass by up to 15 degrees.
constexpr double kMaximumDisturbance = 0.25;

std::unique_ptr<const GeographicLib::MagneticModel> loadModel()
{
    const QString metadata = QStringLiteral(":/magnetic/") + kModelName + QStringLiteral(".wmm");
    const auto directory = unpackGeographicLibData({metadata, metadata + QStringLiteral(".cof")});
    if (!directory) {
        return nullptr;
    }
    try {
        return std::make_unique<const GeographicLib::MagneticModel>(kModelName.data(), QFile::encodeName(directory->path()).toStdString());
    } catch (const std::exception& error) {
        qCWarning(GeomagneticFieldLog) << "Cannot load the magnetic model:" << error.what();
        return nullptr;
    }
}

}  // namespace

bool GeomagneticField::matches(const MagneticFieldStrength& measured) const
{
    // The comparison is false for an unknown measurement.
    return std::hypot(measured.horizontal - strength.horizontal, measured.down - strength.down) <= kMaximumDisturbance * strength.horizontal;
}

std::optional<GeomagneticField> geomagneticField(const QGeoCoordinate& coordinate, const QDateTime& time)
{
    static const std::unique_ptr<const GeographicLib::MagneticModel> model = loadModel();
    if (!model || !coordinate.isValid()) {
        return std::nullopt;
    }
    const QDate date = time.toUTC().date();
    const double year = date.year() + (date.dayOfYear() - 1.) / date.daysInYear();
    double east = 0;
    double north = 0;
    double up = 0;
    (*model)(year, coordinate.latitude(), coordinate.longitude(), 0, east, north, up);
    const double horizontal = std::hypot(east, north);
    if (horizontal < kMinimumHorizontalFieldNanotesla) {
        return std::nullopt;
    }
    return GeomagneticField{.declination = qRadiansToDegrees(std::atan2(east, north)), .strength = {.horizontal = horizontal, .down = -up}};
}
