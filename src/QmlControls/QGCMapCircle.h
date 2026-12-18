#pragma once

#include <QtCore/QObject>
#include <QtPositioning/QGeoCoordinate>
#include <QtQmlIntegration/QtQmlIntegration>

#include "Fact.h"

/// \brief The QGCMapCircle represents a circular area which can be displayed on a Map control.
///
class QGCMapCircle : public QObject
{
    Q_OBJECT
    QML_ELEMENT

public:
    QGCMapCircle(QObject* parent = nullptr);
    QGCMapCircle(const QGeoCoordinate& center, double radius, QObject* parent = nullptr);
    QGCMapCircle(const QGeoCoordinate& center, double radius, bool showRotation, bool clockwiseRotation, QObject* parent = nullptr);
    QGCMapCircle(const QGCMapCircle& other, QObject* parent = nullptr);

    const QGCMapCircle& operator=(const QGCMapCircle& other);

    // clang-format off
    Q_PROPERTY(Fact* radius READ radius CONSTANT)

    Q_PROPERTY(bool           dirty             READ dirty             WRITE setDirty             NOTIFY dirtyChanged)
    Q_PROPERTY(QGeoCoordinate center            READ center            WRITE setCenter            NOTIFY centerChanged)
    Q_PROPERTY(bool           interactive       READ interactive       WRITE setInteractive       NOTIFY interactiveChanged)
    Q_PROPERTY(bool           showRotation      READ showRotation      WRITE setShowRotation      NOTIFY showRotationChanged)
    Q_PROPERTY(bool           clockwiseRotation READ clockwiseRotation WRITE setClockwiseRotation NOTIFY clockwiseRotationChanged)
    /// true: The circle is being dragged on the map. Work which follows the circle can wait until the drag ends.
    Q_PROPERTY(bool           dragging          READ dragging          WRITE setDragging          NOTIFY draggingChanged)
    // clang-format on

    /// Saves the polygon to the json object.
    ///     @param json Json object to save to
    void saveToJson(QJsonObject& json);

    /// Load a circle from json
    ///     @param json Json object to load from
    ///     @param errorString Error string if return is false
    /// @return true: success, false: failure (errorString set)
    bool loadFromJson(const QJsonObject& json, QString& errorString);

    // Property methods

    bool dirty(void) const { return _dirty; }
    QGeoCoordinate center(void) const { return _center; }
    Fact* radius(void) { return &_radius; }
    bool interactive(void) const { return _interactive; }
    bool showRotation(void) const { return _showRotation; }
    bool clockwiseRotation(void) const { return _clockwiseRotation; }
    bool dragging(void) const { return _dragging; }

    void setDirty(bool dirty);
    void setCenter(QGeoCoordinate newCenter);
    void setInteractive(bool interactive);
    void setShowRotation(bool showRotation);
    void setClockwiseRotation(bool clockwiseRotation);
    void setDragging(bool dragging);

    static constexpr const char* jsonCircleKey = "circle";

signals:
    void dirtyChanged(bool dirty);
    void centerChanged(QGeoCoordinate center);
    void interactiveChanged(bool interactive);
    void showRotationChanged(bool showRotation);
    void clockwiseRotationChanged(bool clockwiseRotation);
    void draggingChanged(bool dragging);

private slots:
    void _setDirty(void);

private:
    void _init(void);

    bool _dirty;
    QGeoCoordinate _center;
    Fact _radius;
    bool _interactive;
    bool _showRotation;
    bool _clockwiseRotation;
    bool _dragging = false;

    QMap<QString, FactMetaData*> _nameToMetaDataMap;

    static constexpr const char* _jsonCenterKey = "center";
    static constexpr const char* _jsonRadiusKey = "radius";
    static constexpr const char* _radiusFactName = "Radius";
};
