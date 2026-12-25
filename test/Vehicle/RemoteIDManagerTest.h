#pragma once

#include "BaseClasses/VehicleTest.h"

class RemoteIDManagerTest : public VehicleTestNoInitialConnect
{
    Q_OBJECT

public:
    explicit RemoteIDManagerTest(QObject* parent = nullptr)
        : VehicleTestNoInitialConnect(parent)
    {}

private slots:
    void init() override;

    void _operatorIDBroadcastGating();
    void _operatorIDBroadcastNullPadded();
    void _basicIDMissingFlagFollowsArmStatusError();
    void _liveGpsFailureDiagnostics_data();
    void _liveGpsFailureDiagnostics();
    void _fixedLocationPolicy_data();
    void _fixedLocationPolicy();
    void _gpsAltitudePolicy_data();
    void _gpsAltitudePolicy();
    void _liveGpsArrivalBudget_data();
    void _liveGpsArrivalBudget();
};
