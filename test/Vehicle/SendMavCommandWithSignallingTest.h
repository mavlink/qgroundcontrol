#pragma once

#include "BaseClasses/VehicleTest.h"
#include "Vehicle.h"

class SendMavCommandWithSignallingTest : public VehicleTestNoInitialConnect
{
    Q_OBJECT

public:
    explicit SendMavCommandWithSignallingTest(QObject* parent = nullptr)
        : VehicleTestNoInitialConnect(parent)
    {}

private slots:
    void _performTestCases();
    void _duplicateCommand();
    void _oneResultPerCommand();
};
