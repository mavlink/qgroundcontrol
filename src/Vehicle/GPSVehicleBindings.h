#pragma once

#include <QtCore/QObject>

class GPSCorrectionManager;
class LinkConfiguration;
class Vehicle;

class GPSVehicleBindings final : public QObject
{
    Q_OBJECT

public:
    /// Route corrections to live vehicles and follow the active vehicle's primary link.
    static void bindCorrections(GPSCorrectionManager* corrections);

    /// Follow the active link without changing the correction outputs.
    static void bindActiveLink(GPSCorrectionManager* corrections);

private:
    explicit GPSVehicleBindings(GPSCorrectionManager* corrections);
    void _followActiveVehicle(Vehicle* vehicle);
    void _followActiveLink(const LinkConfiguration* config);
    void _updateActiveLink(const LinkConfiguration* config);

    GPSCorrectionManager* const _corrections;
    QMetaObject::Connection _primaryLinkConnection;
    QMetaObject::Connection _linkLatencyConnection;
};
