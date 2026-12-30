#pragma once

#include "BaseClasses/VehicleTest.h"

class VehicleComponent;
class VehicleSummaryItem;

/// What the ArduPilot row-page components show on the Summary page, read from ArduPilot MockLink parameters
class APMSummaryItemsTest : public VehicleTest
{
    Q_OBJECT

public:
    explicit APMSummaryItemsTest(QObject* parent = nullptr)
        : VehicleTest(parent)
    {
        setAutopilotType(MAV_AUTOPILOT_ARDUPILOTMEGA);
        setWaitFor(WaitFor::Parameters);
    }

private slots:
    void _summaryItems_data();
    void _summaryItems();
    void _summaryItemsOnOtherFirmware_data();
    void _summaryItemsOnOtherFirmware();
    void _summaryItemsChangedWithParameter();

private:
    static QString _describe(const VehicleSummaryItem& item);
    VehicleComponent* _component(const QString& name) const;
    void _verifySummaryItems(const QString& component, const QVariantMap& params, const QStringList& expectedItems);
};
