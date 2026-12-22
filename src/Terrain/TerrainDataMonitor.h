#pragma once

#include <functional>
#include <optional>

#include <QtCore/QByteArray>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QStringList>

class QNetworkAccessManager;

/// What tilejson.json says about the published QGC terrain tiles
struct TerrainDataInfo
{
    QString version;
    QString noticeText;  ///< what was wrong with the version before; empty when the publisher gave none

    /// Empty, with a warning saying which, if the body is not JSON or has no version
    static std::optional<TerrainDataInfo> fromTileJson(const QByteArray& tileJson);
};

/// What the tile cache did when it was given the published version
struct TerrainCacheUpdate
{
    bool tilesDeleted = false;    ///< it held tiles of another version
    QStringList deletedTileSets;  ///< names of the offline terrain tile sets, deleted too
};

/// Checks the data version of the QGC terrain tiles (QGCTerrainElevationProvider), once a session.
///
/// A new version is published only to correct an error in the data, and the tile cache never
/// expires a tile, so cached tiles of an older version would be used indefinitely. The tile cache
/// records the version its tiles of this provider belong to. When the published version differs,
/// the cache deletes those tiles and the offline terrain tile sets as it records the new
/// version, and the user is told why with the publisher's notice. Nothing is downloaded again in
/// their place.
///
/// Until the check has succeeded, nothing may fetch a tile of this provider from the network
/// (whenVersionChecked): the cache would take it for a tile of the version it has recorded. Cached
/// tiles are used all the while, so a session with no connection keeps its terrain.
class TerrainDataMonitor : public QObject
{
    Q_OBJECT

public:
    explicit TerrainDataMonitor(QObject* parent = nullptr);

    static TerrainDataMonitor* instance();

    /// Checks the published version, unless this session already has or a check is under way
    void check();

    bool versionChecked() const { return _versionChecked; }

    /// Reports whether the version is checked: at once if it is, and otherwise when a check
    /// finishes, starting one if need be. That is the only retry of a check that failed.
    /// @param context @a done is dropped if this is destroyed first
    void whenVersionChecked(const QObject* context, std::function<void(bool versionChecked)> done);

signals:
    /// Tiles of the previous version were deleted from the cache: drop anything decoded from them
    void dataVersionChanged(const QString& version);

    void checkFinished(bool versionChecked);

protected:
    /// Fetches tilejson.json and reports its body, or nothing if the server was not reached
    virtual void _fetchTileJson(std::function<void(std::optional<QByteArray> tileJson)> done);

    /// Has the tile cache record the published version, deleting the provider's tiles and the
    /// offline tile sets if they belong to another one.
    /// Reports what was deleted, or nothing if the cache failed.
    virtual void _updateCachedVersion(const QString& version, std::function<void(std::optional<TerrainCacheUpdate> update)> done);

private:
    void _finishCheck(bool versionChecked);
    void _tellUser(const TerrainDataInfo& info, const TerrainCacheUpdate& update);

    /// Created on first use (see the constructor note in the .cc file)
    QNetworkAccessManager* _networkManager = nullptr;
    bool _checking = false;
    bool _versionChecked = false;
};
