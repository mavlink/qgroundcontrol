#pragma once

#include <algorithm>
#include <cstdint>

#include <QtCore/QList>
#include <QtCore/QString>

#include "FirmwareFlightMode.h"
#include "MAVLinkEnums.h"
#include "QGCMAVLinkTypes.h"

class Vehicle;

/// Firmware queries used by vehicle capability and readiness checks.
class FirmwareFeatures
{
public:
    virtual ~FirmwareFeatures() = default;

    enum FirmwareCapabilities
    {
        // clang-format off
        SetFlightModeCapability          = 1 << 0, ///< Flight mode changes are supported
        PauseVehicleCapability           = 1 << 1, ///< Vehicle supports pausing at current location
        GuidedModeCapability             = 1 << 2, ///< Vehicle supports guided mode commands
        OrbitModeCapability              = 1 << 3, ///< Vehicle supports orbit mode
        TakeoffVehicleCapability         = 1 << 4, ///< Vehicle supports taking off
        ROIModeCapability                = 1 << 5, ///< Vehicle supports ROI (both in Fly guided mode and from Plan creation)
        ChangeHeadingCapability          = 1 << 6, ///< Vehicle supports changing heading at current location
        GuidedTakeoffCapability          = 1 << 7, ///< Vehicle supports guided takeoff
        VTOLMulticopterTakeoffCapability = 1 << 8, ///< VTOL supports MAV_CMD_NAV_TAKEOFF while remaining in multicopter mode
        LoiterToAltSlopeCapability       = 1 << 9, ///< Forward flight changes altitude on the way to MAV_CMD_NAV_LOITER_TO_ALT, not only in the loiter
        VTOLVerticalLandCapability       = 1 << 10, ///< VTOL lands vertically for MAV_CMD_NAV_LAND unless configured otherwise
        // clang-format on
    };

    virtual bool isCapable(const Vehicle* vehicle, FirmwareCapabilities capabilities) const = 0;
    virtual bool supportsThrottleModeCenterZero() const = 0;
    virtual bool supportsNegativeThrust(Vehicle* vehicle) const = 0;
    virtual bool supportsJSButton() const = 0;
    virtual bool supportsRadio() const = 0;
    virtual bool supportsMotorInterference() const = 0;
    virtual bool supportsSmartRTL() const = 0;
    virtual QList<MAV_CMD> supportedMissionCommands(QGCMAVLinkTypes::VehicleClass_t vehicleClass) const = 0;

    /// @return true: every one of \a commands is supported, which an empty supportedMissionCommands() list means for any command
    bool supportsMissionCommands(const QList<MAV_CMD>& commands, QGCMAVLinkTypes::VehicleClass_t vehicleClass = QGCMAVLinkTypes::VehicleClassGeneric) const
    {
        const QList<MAV_CMD> supported = supportedMissionCommands(vehicleClass);
        return supported.isEmpty() || std::ranges::all_of(commands, [&supported](MAV_CMD command) { return supported.contains(command); });
    }

    using GuidedAction = GuidedActionFlightModes::Action;

    virtual GuidedActionFlightModes guidedActionFlightModes(const Vehicle& vehicle, GuidedAction action) const = 0;

    /// Resolve a mode name to the MAVLink fields without commanding the vehicle.
    virtual bool setFlightMode(const QString& flightMode, uint8_t* baseMode, uint32_t* customMode) const = 0;
};
