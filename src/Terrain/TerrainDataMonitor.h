#pragma once

#include <chrono>
#include <functional>
#include <optional>

#include <QtCore/QByteArray>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QTimer>

class QNetworkAccessManager;

/// What tilejson.json says about the published QGC terrain tiles
struct TerrainDataInfo
{
    QString version;
    bool critical = false;  ///< the notice is an error users must act on
    QString noticeText;     ///< empty when the publisher gave none

    /// Empty, with a warning saying which, if the body is not JSON or has no version
    static std::optional<TerrainDataInfo> fromTileJson(const QByteArray& tileJson);
};

/// Follows the data version of the QGC terrain tiles (QGCTerrainElevationProvider).
///
/// The tiles are replaced in place when a generator bug is fixed, and the tile cache never expires
/// a tile, so cached tiles of an older version would be used indefinitely. The tile cache records
/// the version its tiles of this provider belong to. When the published version differs, the
/// cache deletes those tiles as it records the new version, and the user is told why with the
/// publisher's notice. A failed check changes nothing: offline users keep their tiles.
class TerrainDataMonitor : public QObject
{
    Q_OBJECT

public:
    explicit TerrainDataMonitor(QObject* parent = nullptr);

    static TerrainDataMonitor* instance();

    /// Checks the published version now, then at every kCheckInterval. A check that cannot
    /// reach the server is retried sooner, after kFirstRetryDelay and then twice as long each time.
    void start();

    /// Acts on a fetched tilejson.json
    void processTileJson(const QByteArray& tileJson);

    /// The tile cache has yet to answer a version update, which may delete the provider's tiles:
    /// a tile saved now would be taken for the new version
    bool updatingCachedVersion() const { return _updating; }

    /// Counts the data versions this session has seen replaced: one for each dataVersionChanged
    int dataGeneration() const { return _dataGeneration; }

    /// True if a tile requested when dataGeneration() was @a generationWhenRequested may be of a
    /// version that was replaced since, or is being replaced now. Saved behind the deletion of that
    /// version's tiles, it would be kept as one of the new version.
    bool tileMayBeReplaced(int generationWhenRequested) const
    {
        return (generationWhenRequested != _dataGeneration) || _updating;
    }

signals:
    /// Tiles of the previous version were deleted from the cache, or were replaced on the server
    /// during this session: drop anything decoded from them
    void dataVersionChanged(const QString& version);

protected:
    /// Fetches tilejson.json and reports its body, or nothing if the server was not reached
    virtual void _fetchTileJson(std::function<void(std::optional<QByteArray> tileJson)> done);

    /// Has the tile cache record the published version, deleting the provider's tiles if they
    /// belong to another one. Offline tile sets then start to download theirs again.
    /// Reports whether any were deleted, or nothing if the cache failed.
    virtual void _updateCachedVersion(const QString& version,
                                      std::function<void(std::optional<bool> tilesDeleted)> done);

    void _check();

    /// Single shot: each check sets the delay to the next one
    QTimer _checkTimer;

    /// tilejson.json is served with a five-minute max-age; a session that runs for days still
    /// sees an update within the hour
    static constexpr std::chrono::minutes kCheckInterval{60};
    /// QGC is often started before the network is up
    static constexpr std::chrono::minutes kFirstRetryDelay{1};

private:
    void _cachedVersionUpdated(const TerrainDataInfo& info, std::optional<bool> tilesDeleted);

    QNetworkAccessManager* _networkManager = nullptr;
    std::chrono::minutes _retryDelay = kFirstRetryDelay;
    /// Published version as of the last check that the tile cache recorded, empty before the
    /// first. A different version at a later check means tiles decoded this session were replaced.
    QString _sessionVersion;
    int _dataGeneration = 0;
    bool _started = false;
    bool _checking = false;
    bool _updating = false;
};
