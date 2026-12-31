#pragma once

#include <chrono>
#include <cstdint>

#include <QtCore/QObject>
#include <QtCore/QVariant>
#include <QtCore/QtNumeric>

#include "GCSMotionReport.h"

class Vehicle;

class FollowMe : public QObject
{
    Q_OBJECT
    Q_MOC_INCLUDE("Vehicle.h")

public:
    explicit FollowMe(QObject* parent = nullptr);
    ~FollowMe();

    static FollowMe* instance();
    void init();

    using GCSMotionReport = ::GCSMotionReport;

signals:
    void motionReportReady(Vehicle* vehicle, const FollowMe::GCSMotionReport& report, uint8_t estimationCapabilities);

private slots:
    void _gcsPositionReported();
    void _sendGCSMotionReport();
    void _settingsChanged(QVariant value);
    void _vehicleAdded(Vehicle* vehicle);
    void _vehicleRemoved(Vehicle* vehicle);
    void _enableIfVehicleInFollow();

private:
    enum FollowMode
    {
        MODE_NEVER,
        MODE_ALWAYS,
        MODE_FOLLOWME
    };

    void _disableFollowSend();
    void _enableFollowSend();
    bool _isFollowFlightMode(const Vehicle* vehicle, const QString& flightMode);

    FollowMode _currentMode = MODE_NEVER;
    bool _sending = false;
    quint64 _lastReportedUs = 0;
    double _lastHeading = qQNaN();

    /// Spares slow links the positions of a fast receiver.
    static constexpr std::chrono::milliseconds MINIMUM_REPORT_INTERVAL{150};
};
