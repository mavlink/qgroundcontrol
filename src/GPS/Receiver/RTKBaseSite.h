#pragma once

#include <optional>

#include <QtCore/QJsonObject>
#include <QtCore/QString>
#include <QtQmlIntegration/QtQmlIntegration>

/// A WGS84 position in degrees with ellipsoid height and accuracy in meters.
struct RTKBaseSite
{
    Q_GADGET
    QML_VALUE_TYPE(rtkBaseSite)

    // clang-format off
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(double latitude MEMBER latitude FINAL)
    Q_PROPERTY(double longitude MEMBER longitude FINAL)
    Q_PROPERTY(double altitude MEMBER altitude FINAL)
    Q_PROPERTY(double accuracy MEMBER accuracy FINAL)
    Q_PROPERTY(double antennaHeight MEMBER antennaHeight FINAL)
    Q_PROPERTY(double antennaAltitude READ antennaAltitude FINAL)
    Q_PROPERTY(bool unusualHeight READ unusualHeight FINAL)
    // clang-format on

public:
    static constexpr int MAX_NAME_LENGTH = 64;

    QString name;
    double latitude = 0.;
    double longitude = 0.;
    double altitude = 0.;
    double accuracy = 0.;
    double antennaHeight = 0.;

    /// Ellipsoid height of the antenna reference point sent to the receiver.
    double antennaAltitude() const { return altitude + antennaHeight; }
    bool unusualHeight() const;

    /// A receiver accepts the position; the name does not matter.
    [[nodiscard]] bool validPosition() const;
    /// The site can be saved: it has a valid position and a usable name.
    [[nodiscard]] bool valid() const;

    /// The site a saved entry holds; empty for an entry that is not a valid site.
    [[nodiscard]] static std::optional<RTKBaseSite> fromJson(const QJsonValue& entry);
    [[nodiscard]] QJsonObject toJson() const;

    bool operator==(const RTKBaseSite&) const = default;
    Q_INVOKABLE bool matchesPosition(const RTKBaseSite& other) const;
};
