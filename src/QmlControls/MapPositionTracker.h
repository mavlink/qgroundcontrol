/****************************************************************************
 *
 * (c) 2009-2024 QGROUNDCONTROL PROJECT <http://www.qgroundcontrol.org>
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

#pragma once

#include <QtCore/QLoggingCategory>
#include <QtCore/QObject>
#include <QtCore/QPointF>
#include <QtCore/QRectF>
#include <QtCore/QTimer>
#include <QtCore/QVariantList>
#include <QtPositioning/QGeoCoordinate>
#include <QtQmlIntegration/qqmlintegration.h>

Q_DECLARE_LOGGING_CATEGORY(MapPositionTrackerLog)

/// Map auto-centering policy shared by the map engines (FlightMap/QtLocation and
/// GeoMap). Owns the decisions of when and where to center:
///   - one-time centering on the first valid vehicle or GCS position
///   - continuous vehicle following (keepVehicleCentered)
///   - occluder following: recenter when the vehicle leaves the viewport or
///     moves under a UI element covering the map (evaluateOccluderFollow)
/// Following pauses while the user interacts with the map and resumes after a
/// cooldown. The consumer owns everything engine-specific: coordinate/screen
/// projection, camera movement and recenter animation.
class MapPositionTracker : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    // clang-format off
    Q_PROPERTY(bool           active                       READ active                       WRITE setActive                       NOTIFY activeChanged)
    Q_PROPERTY(QGeoCoordinate gcsPosition                  READ gcsPosition                  WRITE setGcsPosition                  NOTIFY gcsPositionChanged)
    Q_PROPERTY(QGeoCoordinate vehicleCoordinate            READ vehicleCoordinate            WRITE setVehicleCoordinate            NOTIFY vehicleCoordinateChanged)
    Q_PROPERTY(bool           allowGCSLocationCenter       READ allowGCSLocationCenter       WRITE setAllowGCSLocationCenter       NOTIFY allowGCSLocationCenterChanged)
    Q_PROPERTY(bool           allowVehicleLocationCenter   READ allowVehicleLocationCenter   WRITE setAllowVehicleLocationCenter   NOTIFY allowVehicleLocationCenterChanged)
    Q_PROPERTY(bool           centerGCSWhenVehicleValid    READ centerGCSWhenVehicleValid    WRITE setCenterGCSWhenVehicleValid    NOTIFY centerGCSWhenVehicleValidChanged)
    Q_PROPERTY(bool           keepVehicleCentered          READ keepVehicleCentered          WRITE setKeepVehicleCentered          NOTIFY keepVehicleCenteredChanged)
    Q_PROPERTY(bool           userInteracting              READ userInteracting              WRITE setUserInteracting              NOTIFY userInteractingChanged)
    Q_PROPERTY(bool           animating                    READ animating                    WRITE setAnimating                    NOTIFY animatingChanged)
    Q_PROPERTY(bool           firstVehiclePositionReceived READ firstVehiclePositionReceived WRITE setFirstVehiclePositionReceived NOTIFY firstVehiclePositionReceivedChanged)
    // clang-format on

public:
    explicit MapPositionTracker(QObject* parent = nullptr);

    /// Following resumes this long after the user stops interacting
    static constexpr int kResumeDelayMs = 10000;

    bool active() const { return _active; }

    void setActive(bool active);

    QGeoCoordinate gcsPosition() const { return _gcsPosition; }

    void setGcsPosition(const QGeoCoordinate& position);

    QGeoCoordinate vehicleCoordinate() const { return _vehicleCoordinate; }

    void setVehicleCoordinate(const QGeoCoordinate& coordinate);

    bool allowGCSLocationCenter() const { return _allowGCSLocationCenter; }

    void setAllowGCSLocationCenter(bool allow);

    bool allowVehicleLocationCenter() const { return _allowVehicleLocationCenter; }

    void setAllowVehicleLocationCenter(bool allow);

    /// One-time GCS centering also fires while a valid vehicle position exists
    /// (for a map which will keep following the vehicle anyway)
    bool centerGCSWhenVehicleValid() const { return _centerGCSWhenVehicleValid; }

    void setCenterGCSWhenVehicleValid(bool center);

    bool keepVehicleCentered() const { return _keepVehicleCentered; }

    void setKeepVehicleCentered(bool keep);

    /// Whether vehicle following is active, has a valid coordinate and is not paused.
    Q_INVOKABLE bool shouldFollowVehicle() const;

    bool userInteracting() const { return _userInteracting; }

    void setUserInteracting(bool interacting);

    /// Give a one-shot map action the same pause in following as a manual pan.
    Q_INVOKABLE void pauseFollowing();

    /// Re-center on the vehicle when following is active and not paused.
    Q_INVOKABLE void centerVehicleIfFollowing();

    /// Consumer's recenter animation is running: occluder evaluation is skipped
    bool animating() const { return _animating; }

    void setAnimating(bool animating);

    /// Writable: consumers set it true to suppress the one-time vehicle
    /// centering (e.g. after fitting the view to mission items instead)
    bool firstVehiclePositionReceived() const { return _firstVehiclePositionReceived; }

    void setFirstVehiclePositionReceived(bool received);

    /// Occluder-follow evaluation, called periodically by the consumer with the
    /// vehicle's current screen position, the viewport rect and the (possibly
    /// empty) list of rects covered by UI elements. Emits
    /// recenterVehicleTo(viewportRect.center()) when the vehicle is outside the
    /// viewport or under an occluder.
    Q_INVOKABLE void evaluateOccluderFollow(const QPointF& vehicleScreenPoint, const QRectF& viewportRect, const QVariantList& occluderRects);

    void setResumeDelayMsForTest(int ms) { _resumeTimer.setInterval(ms); }

signals:
    /// Consumer sets its map center. firstPosition: first vehicle position,
    /// also apply the initial zoom. isVehicle distinguishes vehicle and GCS updates.
    void centerMap(const QGeoCoordinate& coordinate, bool firstPosition, bool isVehicle);
    /// Consumer moves the map (animated) so the vehicle lands at screenPoint
    void recenterVehicleTo(const QPointF& screenPoint);

    void activeChanged();
    void gcsPositionChanged();
    void vehicleCoordinateChanged();
    void allowGCSLocationCenterChanged();
    void allowVehicleLocationCenterChanged();
    void centerGCSWhenVehicleValidChanged();
    void keepVehicleCenteredChanged();
    void userInteractingChanged();
    void animatingChanged();
    void firstVehiclePositionReceivedChanged();

private:
    bool _paused() const { return _userInteracting || _resumeTimer.isActive(); }

    /// One-time vehicle centering; returns true when it centered
    bool _evaluateVehicleOneShot();
    void _evaluateGCSOneShot();
    void _resumeFollowing();

    bool _active = true;
    QGeoCoordinate _gcsPosition;
    QGeoCoordinate _vehicleCoordinate;
    bool _allowGCSLocationCenter = false;
    bool _allowVehicleLocationCenter = false;
    bool _centerGCSWhenVehicleValid = false;
    bool _keepVehicleCentered = false;
    bool _userInteracting = false;
    bool _animating = false;
    bool _firstVehiclePositionReceived = false;
    bool _firstGCSPositionReceived = false;
    QTimer _resumeTimer;
};
