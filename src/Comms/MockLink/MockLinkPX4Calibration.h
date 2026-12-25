#pragma once

#include "QGCMutex.h"

class MockLink;

/// \brief Simulates the PX4 commander magnetometer and accelerometer calibration protocols for MockLink.
///
/// Replays the [cal] STATUSTEXT protocol emitted by the PX4 firmware
/// (src/modules/commander/mag_calibration.cpp, accelerometer_calibration.cpp and
/// calibration_routines.cpp). Magnetometer:
///
///     [cal] calibration started: 2 mag
///     [cal] <side> orientation detected
///     [cal] <side> side calibration: progress <N>
///     [cal] <side> side done, rotate to a different side
///     [cal] progress <100>
///     [cal] calibration done: mag
///
/// Accelerometer:
///
///     [cal] calibration started: 2 accel
///     [cal] <side> orientation detected
///     [cal] Hold still, measuring <side> side
///     [cal] <side> side result: [x y z]
///     [cal] progress <17*doneCount>
///     [cal] <side> side done, rotate to a different side
///     [cal] calibration done: accel
///
/// The simulation is pose-driven: a unit test places the simulated vehicle into a
/// pose with setPose(). On subsequent 10Hz ticks the state machine detects the
/// orientation, simulates the rotation/sampling phase and completes the side.
/// Setting a pose for an already completed side emits
/// "[cal] <side> side already completed", matching firmware behavior.
///
/// All six sides are required, matching CAL_MAG_SIDES=63 in PX4MockLink.params.
///
/// An all-zero MAV_CMD_PREFLIGHT_CALIBRATION while a calibration is active cancels
/// it with "[cal] calibration cancelled" (see PX4 calibrate_cancel_check()).
class MockLinkPX4Calibration
{
public:
    /// Vehicle poses. Order matches the PX4 detect_orientation_return enum.
    enum class Pose
    {
        None = -1,
        TailDown = 0,  ///< "back"  accel [  g,  0,  0 ]
        NoseDown,      ///< "front" accel [ -g,  0,  0 ]
        Left,          ///< "left"  accel [  0,  g,  0 ]
        Right,         ///< "right" accel [  0, -g,  0 ]
        UpsideDown,    ///< "up"    accel [  0,  0,  g ]
        RightSideUp,   ///< "down"  accel [  0,  0, -g ]
    };
    static constexpr int kSideCount = 6;

    explicit MockLinkPX4Calibration(MockLink* mockLink);

    /// Starts simulated mag calibration: sends "[cal] calibration started: 2 mag"
    /// and resets the side state machine.
    void startMagCalibration();

    /// Starts simulated accel calibration: sends "[cal] calibration started: 2 accel"
    /// and resets the side state machine.
    void startAccelCalibration();

    /// Starts simulated barometer calibration: sends "[cal] calibration started: 2 baro", then after a short
    /// delay either stores the calibration and reports done, or reports that no GPS was available.
    void startBaroCalibration(bool fails);

    /// Starts simulated level horizon calibration: sends "[cal] calibration started: 2 level", then after a short
    /// delay either stores the board offsets and reports done, or reports that the vehicle moved.
    void startLevelCalibration(bool fails);

    /// Starts simulated gyroscope calibration: sends "[cal] calibration started: 2 gyro", then after a short
    /// delay either stores the calibration and reports done, or reports that the vehicle moved.
    void startGyroCalibration(bool fails);

    /// Makes the simulated barometer, level horizon and gyroscope calibrations run until they are cancelled
    void setInlineCalibrationStalls(bool stalls);

    /// Handles an all-zero MAV_CMD_PREFLIGHT_CALIBRATION (cancel request).
    ///     @return true if a calibration was active and has been cancelled
    bool cancel();

    /// Ends the running calibration the way the firmware does when it fails: it reports the failure and stops.
    ///     @return true if a calibration was active
    bool fail();

    bool calibrationActive() const;

    /// Test API: places the simulated vehicle into the given pose. The state
    /// machine advances on subsequent 10Hz ticks. Thread-safe.
    void setPose(Pose pose);

    /// Called by MockLink::run10HzTasks on the worker thread.
    void run10HzTasks();

private:
    enum class CalType
    {
        None,
        Mag,
        Accel,
        Baro,
        Level,
        Gyro,
    };

    static QString _calTypeName(CalType calType);
    void _finishCalibration(CalType calType) QGC_REQUIRES(_mutex);

    void _startCalibration(CalType calType);
    void _sideTick() QGC_REQUIRES(_mutex);
    void _magSideTick() QGC_REQUIRES(_mutex);
    void _accelSideTick() QGC_REQUIRES(_mutex);
    void _detectPose() QGC_REQUIRES(_mutex);
    int _doneCount() const QGC_REQUIRES(_mutex);

    MockLink* _mockLink = nullptr;

    mutable QGCMutex _mutex;
    CalType _calType QGC_GUARDED_BY(_mutex) = CalType::None;
    int _requestedPose QGC_GUARDED_BY(_mutex) = -1;     ///< Pose set by test, -1 when consumed/none
    int _activeSide QGC_GUARDED_BY(_mutex) = -1;        ///< Side currently calibrating, -1 when waiting for pose
    int _sideTickCount QGC_GUARDED_BY(_mutex) = 0;      ///< Ticks elapsed in the active side
    int _finishTickCount QGC_GUARDED_BY(_mutex) = -1;   ///< Ticks elapsed in the finishing phase, -1 when not finishing
    bool _baroFails QGC_GUARDED_BY(_mutex) = false;     ///< The simulated barometer calibration reports no GPS
    bool _levelFails QGC_GUARDED_BY(_mutex) = false;    ///< The simulated level calibration reports motion
    bool _gyroFails QGC_GUARDED_BY(_mutex) = false;     ///< The simulated gyroscope calibration reports motion
    bool _inlineStalls QGC_GUARDED_BY(_mutex) = false;  ///< The simulated barometer, level and gyroscope calibrations never finish
    bool _sideDone[kSideCount] QGC_GUARDED_BY(_mutex) = {};

    static constexpr int kTicksPerSide = 5;   ///< 10Hz ticks to complete one side
    static constexpr int kTicksToFinish = 3;  ///< 10Hz ticks simulating the final calibration calculation
};
