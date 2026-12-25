#pragma once

#include <QtCore/QList>
#include <QtCore/QMap>
#include <QtCore/QString>
#include <QtCore/QVariantList>
#include <QtCore/QVersionNumber>
#include <QtPositioning/QGeoCoordinate>

#include "FollowMe.h"
#include "MAVLinkEnums.h"
#include "QGCMAVLinkTypes.h"
#include "VehicleTypes.h"

class Vehicle;

class VehicleComponent;
class AutoPilotPlugin;
class FactMetaData;
class MavlinkCameraControlInterface;
class QGCCameraManager;
class Autotune;
class VehicleReadiness;
class LinkInterface;
class FactGroup;
class ParameterMetaData;

struct FirmwareFlightMode
{
    FirmwareFlightMode(const QString& mName, uint32_t cMode, bool cbs = false, bool adv = false)
        : mode_name(mName)
        , custom_mode(cMode)
        , canBeSet(cbs)
        , advanced(adv)
    {}

    FirmwareFlightMode(const QString& mName, uint8_t sMode, uint32_t cMode, bool cbs = false, bool adv = false, bool fWing = false, bool mRotor = true)
        : mode_name(mName)
        , standard_mode(sMode)
        , custom_mode(cMode)
        , canBeSet(cbs)
        , advanced(adv)
        , fixedWing(fWing)
        , multiRotor(mRotor)
    {}

    QString mode_name = "Unknown";
    uint8_t standard_mode = 0;
    uint32_t custom_mode = UINT32_MAX;
    bool canBeSet = false;
    bool advanced = false;
    bool fixedWing = false;
    bool multiRotor = true;
};

/*===========================================================================*/

typedef QList<FirmwareFlightMode> FlightModeList;
typedef QMap<uint32_t, QString> FlightModeCustomModeMap;

/// \brief The FirmwarePlugin class represents the methods and objects which are specific to a certain Firmware flight stack.
///
/// This is the only place where flight stack specific code should reside in QGroundControl. The remainder of the
/// QGroundControl source is generic to a common mavlink implementation. The implementation in the base class supports
/// mavlink generic firmware. Override the base clase virtuals to create your own firmware specific plugin.
///
class FirmwarePlugin : public QObject
{
    Q_OBJECT

public:
    explicit FirmwarePlugin(QObject* parent = nullptr);
    virtual ~FirmwarePlugin();

    /// Set of optional capabilites which firmware may support
    enum FirmwareCapabilities
    {
        // clang-format off
        SetFlightModeCapability          = 1 << 0, ///< FirmwarePlugin::setFlightMode method is supported
        PauseVehicleCapability           = 1 << 1, ///< Vehicle supports pausing at current location
        GuidedModeCapability             = 1 << 2, ///< Vehicle supports guided mode commands
        OrbitModeCapability              = 1 << 3, ///< Vehicle supports orbit mode
        TakeoffVehicleCapability         = 1 << 4, ///< Vehicle supports taking off
        ROIModeCapability                = 1 << 5, ///< Vehicle supports ROI (both in Fly guided mode and from Plan creation)
        ChangeHeadingCapability          = 1 << 6, ///< Vehicle supports changing heading at current location
        GuidedTakeoffCapability          = 1 << 7, ///< Vehicle supports guided takeoff
        VTOLMulticopterTakeoffCapability = 1 << 8, ///< VTOL supports MAV_CMD_NAV_TAKEOFF while remaining in multicopter mode
        // clang-format on
    };

    /// Parameter name remapping support:
    /// When firmware renames a parameter across versions, callers should use the *newest* (current)
    /// parameter name. ParameterManager::_remapParamNameToVersion() walks the remap tables backwards
    /// from the highest known minor version down to the vehicle's actual firmware version, translating
    /// new names to old names at each step. If the name is not found in any remap table it passes
    /// through unchanged, so remapping is always safe to run.
    ///
    /// Only list a rename whose value carries over unchanged. The remapped name is read and written with the new name's
    /// metadata, so a rename that also changed units, scale or meaning would show and write wrong values: code must use
    /// such a parameter's real name for the vehicle's version.
    ///
    /// Remap table entries map new_name -> old_name for the version in which the rename occurred.
    /// For example: remapV4_7["PSC_D_POS_P"] = "PSC_POSZ_P" means PSC_POSZ_P was renamed to PSC_D_POS_P in 4.7.

    /// Maps from one parameter name to another (new_name -> old_name for a given version)
    ///     key:    current (new) parameter name
    ///     value:  previous (old) parameter name
    typedef QMap<QString, QString> remapParamNameMap_t;

    /// Maps from firmware minor version to remapParamNameMap_t entry
    ///     key:    firmware minor version in which the rename(s) occurred
    ///     value:  remapParamNameMap_t with new->old mappings for that version
    typedef QMap<int, remapParamNameMap_t> remapParamNameMinorVersionRemapMap_t;

    /// Maps from firmware major version number to remapParamNameMinorVersionRemapMap_t entry
    ///     key:    firmware major version
    ///     value:  remapParamNameMinorVersionRemapMap_t entry
    typedef QMap<int, remapParamNameMinorVersionRemapMap_t> remapParamNameMajorVersionMap_t;

    /// @return The AutoPilotPlugin associated with this firmware plugin. Must be overridden.
    virtual AutoPilotPlugin* autopilotPlugin(Vehicle* vehicle) const;

    /// Called when Vehicle is first created to perform any firmware specific setup.
    virtual void initializeVehicle(Vehicle* /*vehicle*/) {}

    /// @return true: Firmware supports all specified capabilites
    virtual bool isCapable(const Vehicle* /*vehicle*/, FirmwareCapabilities /*capabilities*/) const { return false; }

    /// Returns the list of available flight modes for the Fly View dropdown. This may or may not be the full
    /// list available from the firmware. Call will be made again if advanced mode changes.
    virtual QStringList flightModes(Vehicle* /*vehicle*/) const { return QStringList(); }

    /// Returns the name for this flight mode. Flight mode names must be human readable as well as audio speakable.
    ///     @param base_mode Base mode from mavlink HEARTBEAT message
    ///     @param custom_mode Custom mode from mavlink HEARTBEAT message
    virtual QString flightMode(uint8_t base_mode, uint32_t custom_mode) const;

    /// Sets base_mode and custom_mode to specified flight mode.
    ///     @param[out] base_mode Base mode for SET_MODE mavlink message
    ///     @param[out] custom_mode Custom mode for SET_MODE mavlink message
    virtual bool setFlightMode(const QString& flightMode, uint8_t* base_mode, uint32_t* custom_mode) const;

    /// returns true if this flight stack supports MAV_CMD_DO_SET_MODE
    virtual bool MAV_CMD_DO_SET_MODE_is_supported() const { return false; }

    /// Returns The flight mode which indicates the vehicle is paused
    virtual QString pauseFlightMode() const { return QString(); }

    /// Returns the flight mode for running missions
    virtual QString missionFlightMode() const { return QString(); }

    /// Returns the flight mode for RTL
    virtual QString rtlFlightMode() const { return QString(); }

    /// Returns the flight mode for Smart RTL
    virtual QString smartRTLFlightMode() const { return QString(); }

    virtual bool supportsSmartRTL() const { return false; }

    /// @return true if the vehicle flies the leg into a MAV_CMD_NAV_SPLINE_WAYPOINT as a curve
    virtual bool supportsSplineWaypoints(const Vehicle* /*vehicle*/) const { return false; }

    /// Returns the flight mode for Land
    virtual QString landFlightMode() const { return QString(); }

    /// Returns the flight mode for TakeOff
    virtual QString takeOffFlightMode() const { return QString(); }

    /// Returns the flight mode for Motor Detection
    virtual QString motorDetectionFlightMode() const { return QString(); }

    /// Returns the flight mode for Stabilized
    virtual QString stabilizedFlightMode() const { return QString(); }

    /// Returns the flight mode to use when the operator wants to take back control from autonomouse flight.
    virtual QString takeControlFlightMode() const { return QString(); }

    /// Returns whether the vehicle is in guided mode or not.
    virtual bool isGuidedMode(const Vehicle* /*vehicle*/) const { return false; }

    /// Returns the flight mode which the vehicle will be in if it is performing a goto location
    virtual QString gotoFlightMode() const { return QString(); }

    /// Returns the flight mode which the vehicle will be for follow me
    virtual QString followFlightMode() const { return QString(); }

    /// Set guided flight mode
    virtual void setGuidedMode(Vehicle* vehicle, bool guidedMode) const;

    /// Causes the vehicle to stop at current position. If guide mode is supported, vehicle will be let in guide mode.
    /// If not, vehicle will be left in Loiter.
    virtual void pauseVehicle(Vehicle* vehicle) const;

    /// Command vehicle to return to launch
    virtual void guidedModeRTL(Vehicle* vehicle, bool smartRTL) const;

    /// Command vehicle to land at current location
    virtual void guidedModeLand(Vehicle* vehicle) const;

    /// Command vehicle to takeoff from current location to the specified height.
    virtual void guidedModeTakeoff(Vehicle* vehicle, double takeoffAltRel) const;

    /// Command vehicle to rotate towards specified location.
    virtual void guidedModeChangeHeading(Vehicle* vehicle, const QGeoCoordinate& headingCoord) const;

    /// Command vehicle to set a Region Of Interest at the specified location.
    ///     @param roiCenterCoord ROI location (altitude within the coordinate is ignored)
    ///     @param relativeAltitudeMeters ROI altitude in meters above home
    /// @return true: ROI command sent, false: unable to send
    virtual bool guidedModeROI(Vehicle* vehicle, const QGeoCoordinate& roiCenterCoord, double relativeAltitudeMeters) const;

    /// @return The minimum takeoff altitude (relative) for guided takeoff.
    virtual double minimumTakeoffAltitudeMeters(Vehicle* /*vehicle*/) const { return 3.048; }

    /// @return The maximum horizontal groundspeed for a multirotor.
    virtual double maximumHorizontalSpeedMultirotorMetersSecond(Vehicle* /*vehicle*/) const { return NAN; }

    /// @return The maximum equivalent airspeed setpoint.
    virtual double maximumEquivalentAirspeed(Vehicle* /*vehicle*/) const { return NAN; }

    /// @return The minimum equivalent airspeed setpoint
    virtual double minimumEquivalentAirspeed(Vehicle* /*vehicle*/) const { return NAN; }

    /// @return Return true if the GCS has enabled Grip_enable option
    virtual bool hasGripper(const Vehicle* /*vehicle*/) const { return false; }

    /// @return Return true if we have received the ground speed limits for the mulirotor.
    virtual bool mulirotorSpeedLimitsAvailable(Vehicle* /*vehicle*/) const { return false; }

    /// @return Return true if we have received the airspeed limits for fixed wing.
    virtual bool fixedWingAirSpeedLimitsAvailable(Vehicle* /*vehicle*/) const { return false; }

    /// Command the vehicle to start a takeoff
    virtual void startTakeoff(Vehicle* vehicle) const;

    /// Command the vehicle to start the mission
    virtual void startMission(Vehicle* vehicle) const;

    /// Command vehicle to move to specified location (altitude is ignored, vehicle uses current altitude)
    /// @return true: goto command accepted, false: goto failed (vehicle not moved)
    virtual bool guidedModeGotoLocation(Vehicle* vehicle, const QGeoCoordinate& gotoCoord, double forwardFlightLoiterRadius = 0.0) const;

    /// Command vehicle to change altitude
    ///     @param altitudeChange If > 0, go up by amount specified, if < 0, go down by amount specified
    ///     @param pauseVehicle true: pause vehicle prior to altitude change
    virtual void guidedModeChangeAltitude(Vehicle* vehicle, double altitudeChange, bool pauseVehicle);

    /// Command vehicle to change groundspeed
    ///     @param groundspeed Groundspeed in m/s
    virtual void guidedModeChangeGroundSpeedMetersSecond(Vehicle* vehicle, double groundspeed) const;

    /// Command vehicle to change equivalent airspeed
    ///     @param airspeed_equiv Equivalent airspeed in m/s
    virtual void guidedModeChangeEquivalentAirspeedMetersSecond(Vehicle* vehicle, double airspeed_equiv) const;

    /// Default tx mode to apply to joystick axes
    /// TX modes are as outlined here: http://www.rc-airplane-world.com/rc-transmitter-modes.html
    virtual int defaultJoystickTXMode() const { return 2; }

    /// Returns true if the vehicle and firmware supports the use of a throttle joystick that
    /// is zero when centered. Typically not supported on vehicles that have bidirectional
    /// throttle.
    virtual bool supportsThrottleModeCenterZero() const { return true; }

    /// Returns true if the vehicle and firmware supports the use of negative thrust
    /// Typically supported rover.
    virtual bool supportsNegativeThrust(Vehicle* /*vehicle*/) const { return false; }

    /// Returns true if the firmware supports the use of the RC radio and requires the RC radio
    /// setup page. Returns true by default.
    virtual bool supportsRadio() const { return true; }

    /// Returns whether the firmware is expected to provide component metadata.
    virtual bool expectsComponentMetadata() const { return true; }

    /// Returns true if the firmware supports the AP_JSButton library, which allows joystick buttons
    /// to be assigned via parameters in firmware. Default is false.
    virtual bool supportsJSButton() const { return false; }

    /// Returns true if the firmware supports calibrating motor interference offsets for the compass
    /// (CompassMot). Default is true.
    virtual bool supportsMotorInterference() const { return true; }

    /// Returns true if the firmware accepts MAV_CMD_NAV_FENCE_HOME_CIRCLE_INCLUSION fence items. Default is false.
    virtual bool supportsFenceHomeCircle(const Vehicle* /*vehicle*/) const { return false; }

    /// Returns true if the vehicle flies to the fence breach return point. Default is false.
    virtual bool supportsFenceBreachReturnPoint(const Vehicle* /*vehicle*/) const { return false; }

    /// Returns the MAV_FENCE_ACTION values the firmware accepts in MAV_CMD_NAV_SET_FENCE_ACTION fence items,
    /// excluding MAV_FENCE_ACTION_DEFAULT. Default is none: the item is not supported.
    virtual QList<int> supportedFenceBreachActions(const Vehicle* /*vehicle*/) const { return {}; }

    /// Called before any mavlink message is processed by Vehicle such that the firmwre plugin
    /// can adjust any message characteristics. This is handy to adjust or differences in mavlink
    /// spec implementations such that the base code can remain mavlink generic.
    ///     @param vehicle Vehicle message came from
    ///     @param message[in,out] Mavlink message to adjust if needed.
    /// @return false: skip message, true: process message
    virtual bool adjustIncomingMavlinkMessage(Vehicle* /*vehicle*/, mavlink_message_t* /*message*/) { return true; }

    /// Called before any mavlink message is sent to the Vehicle so plugin can adjust any message characteristics.
    /// This is handy to adjust or differences in mavlink spec implementations such that the base code can remain
    /// mavlink generic.
    ///
    /// This method must be thread safe.
    ///
    ///     @param vehicle Vehicle message came from
    ///     @param outgoingLink Link that messae is going out on
    ///     @param message[in,out] Mavlink message to adjust if needed.
    virtual void adjustOutgoingMavlinkMessageThreadSafe(Vehicle* /*vehicle*/, LinkInterface* /*outgoingLink*/, mavlink_message_t* /*message*/) {}

    /// Determines how to handle the first item of the mission item list. Internally to QGC the first item
    /// is always the home position.
    /// Generic stack does not want home position sent in the first position.
    /// Subsequent sequence numbers must be adjusted. This is the mavlink spec default.
    /// @return
    ///     true: Send first mission item as home position to vehicle. When vehicle has no mission items on
    ///             it, it may or may not return a home position back in position 0.
    ///     false: Do not send first item to vehicle, sequence numbers must be adjusted
    virtual bool sendHomePositionToVehicle() const { return false; }

    /// List of supported mission commands. Empty list for all commands supported.
    virtual QList<MAV_CMD> supportedMissionCommands(QGCMAVLinkTypes::VehicleClass_t /*vehicleClass*/) const { return QList<MAV_CMD>(); }

    /// Returns the name of the mission command json override file for the specified vehicle type.
    ///     @param vehicleClass Vehicle class to return file for, VehicleClassGeneric is a request for overrides for all vehicle types
    virtual QString missionCommandOverrides(QGCMAVLinkTypes::VehicleClass_t vehicleClass) const;

    /// Returns the mapping structure which is used to map from one parameter name to another based on firmware version.
    /// See remapParamNameMap_t for details on how remapping works.
    virtual const remapParamNameMajorVersionMap_t& paramNameRemapMajorVersionMap() const;

    /// Returns the highest minor version number that has remap entries for the specified major version.
    /// The remap logic iterates backwards from this version down to the vehicle's actual minor version.
    /// Return VehicleTypes::versionNotSetValue if remapping is not supported for the given major version.
    virtual int remapParamNameHigestMinorVersionNumber(int /*majorVersionNumber*/) const { return VehicleTypes::versionNotSetValue; }

    /// Return the resource file which contains the set of params loaded for offline editing.
    virtual QString offlineEditingParamFile(Vehicle* /*vehicle*/) const { return QString(); }

    /// Return the resource file which contains the vehicle icon used in the flight view when the view is dark (Satellite for instance)
    virtual QString vehicleImageOpaque(const Vehicle* /*vehicle*/) const { return QStringLiteral("/qmlimages/vehicleArrowOpaque.svg"); }

    /// Return the resource file which contains the vehicle icon used in the flight view when the view is light (Map for instance)
    virtual QString vehicleImageOutline(const Vehicle* /*vehicle*/) const { return QStringLiteral("/qmlimages/vehicleArrowOutline.svg"); }

    virtual QVariant expandedToolbarIndicatorSource(const Vehicle* /*vehicle*/, const QString& /*indicatorName*/) const { return QVariant(); }

    /// Returns the list of toolbar tool indicators associated with a vehicle
    ///     signals toolIndicatorsChanged
    /// @return A list of QUrl with the indicators
    virtual const QVariantList& toolIndicators(const Vehicle* vehicle);

    /// Creates vehicle camera manager.
    virtual QGCCameraManager* createCameraManager(Vehicle* vehicle) const;

    /// Camera control.
    virtual MavlinkCameraControlInterface* createCameraControl(const mavlink_camera_information_t* info, Vehicle* vehicle, int compID, QObject* parent = nullptr) const;

    /// Returns a pointer to a dictionary of firmware-specific FactGroups
    virtual QMap<QString, FactGroup*>* factGroups() { return nullptr; }

    /// Returns the data needed to do battery consumption calculations
    ///     @param[out] mAhBattery Battery milliamp-hours rating (0 for no battery data available)
    ///     @param[out] hoverAmps Current draw in amps during hover
    ///     @param[out] cruiseAmps Current draw in amps during cruise
    virtual void batteryConsumptionData(Vehicle* vehicle, int& mAhBattery, double& hoverAmps, double& cruiseAmps) const;

    // Returns the parameter which control auto-disarm. Assume == 0 means no auto disarm
    virtual QString autoDisarmParameter(Vehicle* /*vehicle*/) const { return QString(); }

    /// Used to determine whether a vehicle has a gimbal.
    ///     @param[out] rollSupported Gimbal supports roll
    ///     @param[out] pitchSupported Gimbal supports pitch
    ///     @param[out] yawSupported Gimbal supports yaw
    /// @return true: vehicle has gimbal, false: gimbal support unknown
    virtual bool hasGimbal(Vehicle* vehicle, bool& rollSupported, bool& pitchSupported, bool& yawSupported) const;

    /// Convert from HIGH_LATENCY2.custom_mode value to correct 32 bit value.
    virtual uint32_t highLatencyCustomModeTo32Bits(uint16_t hlCustomMode) const { return hlCustomMode; }

    /// Oldest firmware version which is supported. Null if the firmware has no minimum version.
    /// This is a fixed version which is raised on purpose, not a rolling window.
    virtual QVersionNumber minimumSupportedVersion() const { return QVersionNumber(); }

    /// Warns the user if the vehicle firmware is older than minimumSupportedVersion, or its version is unknown.
    void checkMinimumSupportedVersion(const Vehicle* vehicle) const;

    /// Used to check if running firmware is latest stable version.
    virtual void checkIfIsLatestStable(Vehicle* vehicle) const;

    /// Settings key identifying the stable firmware stream (firmware + vehicle class) for this vehicle
    static QString stableFirmwareSettingsKey(const Vehicle* vehicle);

    /// @return true if latestVersion is newer than seenVersion (or seenVersion is empty/unparseable)
    static bool isStableFirmwareVersionUnseen(const QString& latestVersion, const QString& seenVersion);

    /// Used to check if running current version is equal or higher than the one being compared.
    /// returns 1 if current > compare, 0 if current == compare, -1 if current < compare
    int versionCompare(const Vehicle* vehicle, const QString& compare) const;
    int versionCompare(const Vehicle* vehicle, int major, int minor, int patch) const;

    /// Allows the Firmware plugin to override the facts meta data.
    ///     @param vehicleType - Type of current vehicle
    ///     @param metaData - MetaData for fact
    virtual void adjustMetaData(MAV_TYPE /*vehicleType*/, FactMetaData* /*metaData*/) {}

    /// Sends the appropriate mavlink message for follow me support
    virtual void sendGCSMotionReport(Vehicle* vehicle, const FollowMe::GCSMotionReport& motionReport, uint8_t estimationCapabilities) const;

    /// gets hobbs meter from autopilot. This should be reimplmeented for each firmware
    virtual QString getHobbsMeter(Vehicle* vehicle) const
    {
        Q_UNUSED(vehicle);
        return QStringLiteral("Not Supported");
    }

    /// Creates Autotune object.
    virtual Autotune* createAutotune(Vehicle* vehicle) const;

    /// Creates the vehicle's guided action readiness. The base readiness does not know which flight modes the guided
    /// actions use, so firmware with takeoff or mission modes returns a subclass that declares them.
    virtual VehicleReadiness* createVehicleReadiness(Vehicle* vehicle) const;

    /// Update Available flight modes received from vehicle
    virtual void updateAvailableFlightModes(FlightModeList& flightModeList) { _updateFlightModeList(flightModeList); }

    ParameterMetaData* loadParameterMetaData(const Vehicle* vehicle);
    void cacheParameterMetaDataFile(const QString& metaDataFile);

signals:
    void toolIndicatorsChanged();

protected:
    /// Arms the vehicle with validation and retries
    ///     @return: true - vehicle armed, false - vehicle failed to arm
    bool _armVehicleAndValidate(Vehicle* vehicle) const;

    /// Build + send MAV_CMD_DO_SET_ROI_LOCATION (COMMAND_INT when the vehicle supports it).
    void _sendROICommand(Vehicle* vehicle, const QGeoCoordinate& coord, MAV_FRAME frame, float altitude) const;

    /// Sets the vehicle to the specified flight mode with validation and retries
    ///     @return: true - vehicle in specified flight mode, false - flight mode change failed
    bool _setFlightModeAndValidate(Vehicle* vehicle, const QString& flightMode) const;

    virtual QString _internalParameterMetaDataFile(const Vehicle* /*vehicle*/) const { return QString(); }
    virtual MAV_AUTOPILOT _autopilotType() const { return MAV_AUTOPILOT_GENERIC; }
    virtual ParameterMetaData* _createParameterMetaData() { return nullptr; }
    QString _cachedParameterMetaDataFile(const Vehicle* vehicle) const;

    /// returns url with latest firmware release information.
    virtual QString _getLatestVersionFileUrl(Vehicle* /*vehicle*/) const { return QString(); }

    /// Callback to process file with latest release information
    virtual void _versionFileDownloadFinished(const QString& remoteFile, const QString& localFile, Vehicle* vehicle) const;

    /// Negates NAV_CONTROLLER_OUTPUT.alt_error, for firmware which sends current altitude minus setpoint
    static void _negateNavControllerOutputAltError(mavlink_message_t* message);

    /// Returns regex QString to extract version information from text
    virtual QString _versionRegex() const { return QString(); }

    // Set Custom Mode mapping to Flight Mode String
    void _setModeEnumToModeStringMapping(FlightModeCustomModeMap enumToString) { _modeEnumToString = enumToString; }

    // Convert Base enum to Derived class Enums
    virtual uint32_t _convertToCustomFlightModeEnum(uint32_t val) const { return val; }

    // Update internal mappings for a list of flight modes
    void _updateFlightModeList(FlightModeList& flightModeList);
    void _addNewFlightMode(FirmwareFlightMode& flightMode);

    FlightModeList _flightModeList;
    FlightModeCustomModeMap _modeEnumToString;

    QVariantList _toolIndicatorList;
    QVariantList _modeIndicatorList;
};

/*===========================================================================*/

class FirmwarePluginInstanceData : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

    // support for detecting whether the firmware a vehicle is running
    // supports a given MAV_CMD:
    enum class CommandSupportedResult : uint8_t
    {
        SUPPORTED = 23,
        UNSUPPORTED = 24,
        UNKNOWN = 25,
    };
    // anyVersionSupportsCommand returns true if any version of the
    // firmware has supported cmd.  Used so that extra round-trips to
    // the autopilot to probe for command support are not required.
    virtual CommandSupportedResult anyVersionSupportsCommand(MAV_CMD /*cmd*/) const { return CommandSupportedResult::UNKNOWN; }

    // support for detecting whether the firmware a vehicle is running
    // supports a given MAV_CMD:
    void setCommandSupported(MAV_CMD cmd, CommandSupportedResult status) { MAV_CMD_supported[cmd] = status; }

    CommandSupportedResult getCommandSupported(MAV_CMD cmd) const;

private:
    QMap<MAV_CMD, CommandSupportedResult> MAV_CMD_supported;
};
