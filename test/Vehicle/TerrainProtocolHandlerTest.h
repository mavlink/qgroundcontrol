#pragma once

#include "BaseClasses/VehicleTest.h"

class TerrainProtocolHandlerTest : public VehicleTest
{
    Q_OBJECT

public:
    explicit TerrainProtocolHandlerTest(QObject* parent = nullptr)
        : VehicleTest(parent)
    {}

private slots:
    void _testTerrainDataForARequestedBlock();
};
