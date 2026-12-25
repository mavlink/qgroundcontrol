#pragma once

#include <QtCore/QList>
#include <QtCore/QTemporaryDir>
#include <QtCore/QVariantList>
#include <QtPositioning/QGeoCoordinate>

#include "QmlUITestBase.h"

class GeoMapCamera;
class QQuickItem;

/// UI tests for the map of the Analyze view Log Viewer: the GPS path of a loaded log on the GeoMap.
class LogViewerMapUITest : public QmlUITestBase
{
    Q_OBJECT

protected slots:
    void init() override;

private slots:
    void _pathFittedAndViewKeptAcrossTabs();
    void _pathDrawnAtAltitudeIn3D();
    void _pathRaisedToTerrainOnlyAtLoggedGroundPoint_data();
    void _pathRaisedToTerrainOnlyAtLoggedGroundPoint();
    void _tallPathFittedInViewOnce_data();
    void _tallPathFittedInViewOnce();
    void _smallPathFittedNoNearerThanMapDetail_data();
    void _smallPathFittedNoNearerThanMapDetail();

private:
    /// Starts the UI, loads a DataFlash log of \a logPath in the Log Viewer and shows its Map tab. Returns the map,
    /// null (test failed) on error. With \a takesOff the log records a takeoff after the first path point; without
    /// it the log does not say whether the vehicle was ever on the ground.
    QQuickItem* _openLogOnMapTab(bool takesOff = false, const QList<QGeoCoordinate>& logPath = _logPath);
    static bool _writeGpsBinLog(const QString& filePath, const QList<QGeoCoordinate>& logPath, bool takesOff);
    static GeoMapCamera* _mapCamera(QQuickItem* map);
    /// The coordinates the path ribbon of the map draws
    static QVariantList _drawnCoordinates(QQuickItem* pathRibbon);
    static QGeoCoordinate _logPathCenter();

    static const QList<QGeoCoordinate> _logPath;

    QTemporaryDir _logDir;
};
