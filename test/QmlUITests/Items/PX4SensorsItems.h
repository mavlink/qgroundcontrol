#pragma once

#include <array>

#include "MockLink.h"
#include "QmlItems.h"
#include "SensorsComponentController.h"

/// PX4's Sensors page, SensorsSetup.qml: the calibration rows, and the panel in which the accelerometer and the compass
/// are calibrated. The verify and click functions fail the test: call them in QVERIFY_NO_FAILURE().
class PX4SensorsItems : public QmlItems
{
public:
    using QmlItems::QmlItems;

    using SideState = SensorsComponentController::SideCalState;

    struct Side
    {
        MockLinkPX4Calibration::Pose pose;
        const char* objectName;  ///< Its VehicleRotationCal
        const char* stageSide;   ///< What the stage shows when the vehicle is on this side
    };

    static constexpr std::array<Side, MockLinkPX4Calibration::kSideCount> kSides{{
        {MockLinkPX4Calibration::Pose::RightSideUp, "sensorsCal_downSide", "level"},
        {MockLinkPX4Calibration::Pose::UpsideDown, "sensorsCal_upsideDownSide", "flipped"},
        {MockLinkPX4Calibration::Pose::NoseDown, "sensorsCal_noseDownSide", "nose"},
        {MockLinkPX4Calibration::Pose::TailDown, "sensorsCal_tailDownSide", "tail"},
        {MockLinkPX4Calibration::Pose::Left, "sensorsCal_leftSide", "left"},
        {MockLinkPX4Calibration::Pose::Right, "sensorsCal_rightSide", "right"},
    }};

    /// The controller behind the calibration panel, whose progress the firmware drives; null while no panel shows
    SensorsComponentController* panelController() const;

    /// Clicks a button of the page, which is scrolled to it
    void click(const QString& buttonName) const;

    /// Opens the panel with a row's Calibrate button, and clicks its Start
    void startCalibration(const QString& calibrateButtonName) const;

    /// Waits until a side has \a state
    void verifySide(const Side& side, SideState state) const;
    void verifyAllSides(SideState state) const;

    /// Waits until the stage shows the vehicle on \a side, turning or held still
    void verifyStage(const Side& side, bool rotating) const;

    /// Waits until the panel's counter reads \a text
    void verifyCounter(const QString& text) const;

    /// Waits until an item is gone
    void verifyHidden(const QString& objectName) const;

    /// What the row of a calibration without a panel says; empty while it says nothing
    QString rowStatus(const QString& row) const;
};
