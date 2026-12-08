#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QList>
#include <QtCore/QString>
#include <QtPositioning/QGeoCoordinate>

#include "Fixtures/CannedNetwork.h"
#include "QmlUITestBase.h"

class GeoMapCamera;
class QGCCachedTileSet;

/// Shared plumbing for the offline-maps UI tests: tile sets seeded straight into the live tile
/// cache (no network), editor access on the Maps settings page, and cleanup that removes every
/// set a test created and restores the offline-maps settings facts.
class OfflineMapUITestBase : public QmlUITestBase
{
    Q_OBJECT

protected slots:
    void cleanup() override;

protected:
    // Shared timeouts (file-local constants would collide across suites in a unity build).
    // Patch timeout: tile counting and the map scale need the map's corner picks, which land
    // once the first terrain patches of a freshly opened map exist.
    static constexpr int kItemAppearTimeoutMs = 10000;
    static constexpr int kSettleTimeoutMs = 5000;
    static constexpr int kPatchTimeoutMs = 15000;
    static constexpr int kDownloadTimeoutMs = 10000;
    static constexpr int kActionTimeoutMs = 15000;

    struct SeededTileSet
    {
        QString name;
        QString mapType = QStringLiteral("Bing Road");  ///< Ignored for an elevation set
        bool elevation = false;
        double topLeftLat = 47.6410;
        double topLeftLon = -122.1400;
        double bottomRightLat = 47.6300;
        double bottomRightLon = -122.1290;
        int minZoom = 10;
        int maxZoom = 12;
        quint32 totalTileCount = 4;
        int savedTileCount = 1;  ///< Tiles written into the set, so savedTileSize > 0 (Delete enabled)
    };

    /// Creates a tile set in the live tile cache; the Maps page lists it after loadTileSets().
    /// The set is deleted again in cleanup(). Fails the current test and returns 0 on error.
    quint64 seedTileSet(const SeededTileSet& spec);

    /// Registers a set a test created through the UI (startDownload) for deletion in cleanup()
    void trackSetForCleanup(quint64 setID) { _createdSetIDs.append(setID); }

    /// For a set a test already deleted through the UI: cleanup() must not delete it again
    void untrackSet(quint64 setID) { _createdSetIDs.removeAll(setID); }

    /// A set name unique within the test process, so a set an earlier failed function could not
    /// clean up cannot collide (runs don't share state: the tile cache DB is a per-process temp)
    static QString uniqueSetName(const QString& prefix);

    /// The live manager's listed set with \a name, null if it lists none
    static QGCCachedTileSet* listedSetByName(const QString& name);

    /// Clicks Add on the offline maps page and returns the opened editor, null (test failed) on error
    QQuickItem* openAddNewSet();

    /// Clicks the Edit button of the listed set's row and returns the opened editor, null (test failed) on error
    QQuickItem* openSetInfo(const QString& setName);

    /// The open offline map editor, waiting for it to appear
    QQuickItem* offlineMapEditor(int timeoutMs = 10000);

    /// The editor's own map camera (not a zoom preview's)
    static GeoMapCamera* editorCamera(QQuickItem* editor);

    /// Zooms the editor's map onto a small area, so the viewport's download tile counts are small
    /// and deterministic (the restored shared view can be a whole-earth viewport)
    static bool zoomEditorMapTo(QQuickItem* editor, const QGeoCoordinate& center, double zoomLevel);

    /// Serves tile downloads during a test; outlives the tile sets that are handed its pointer
    CannedNetworkAccessManager _cannedTileServer;

private:
    QList<quint64> _createdSetIDs;
};
