#pragma once

#include <QtCore/QDateTime>
#include <QtCore/QHash>
#include <QtCore/QObject>
#include <QtCore/QQueue>
#include <QtCore/QString>
#include <QtNetwork/QNetworkReply>

#include "QGCMutex.h"
#include "QGCTile.h"

class QGCMapEngineManager;
class TerrainDataMonitor;
class QNetworkAccessManager;

class QGCCachedTileSet : public QObject
{
    Q_OBJECT

    // clang-format off
    Q_PROPERTY(QString   mapTypeStr     READ mapTypeStr     CONSTANT)
    Q_PROPERTY(double    topleftLon     READ topleftLon     CONSTANT)
    Q_PROPERTY(double    topleftLat     READ topleftLat     CONSTANT)
    Q_PROPERTY(double    bottomRightLon READ bottomRightLon CONSTANT)
    Q_PROPERTY(double    bottomRightLat READ bottomRightLat CONSTANT)
    Q_PROPERTY(int       minZoom        READ minZoom        CONSTANT)
    Q_PROPERTY(int       maxZoom        READ maxZoom        CONSTANT)
    Q_PROPERTY(QDateTime creationDate   READ creationDate   CONSTANT)
    Q_PROPERTY(bool      defaultSet     READ defaultSet     CONSTANT)
    Q_PROPERTY(bool      elevation      READ elevation      CONSTANT)
    Q_PROPERTY(bool      downloadable   READ downloadable   CONSTANT)
    Q_PROPERTY(quint64   id             READ id             CONSTANT)

    Q_PROPERTY(QString name               READ name                                 NOTIFY nameChanged)
    Q_PROPERTY(quint32 totalTileCount     READ totalTileCount                       NOTIFY totalTileCountChanged)
    Q_PROPERTY(QString totalTileCountStr  READ totalTileCountStr                    NOTIFY totalTileCountChanged)
    Q_PROPERTY(quint64 totalTilesSize     READ totalTilesSize                       NOTIFY totalTilesSizeChanged)
    Q_PROPERTY(QString totalTilesSizeStr  READ totalTilesSizeStr                    NOTIFY totalTilesSizeChanged)
    Q_PROPERTY(quint32 uniqueTileCount    READ uniqueTileCount                      NOTIFY uniqueTileCountChanged)
    Q_PROPERTY(QString uniqueTileCountStr READ uniqueTileCountStr                   NOTIFY uniqueTileCountChanged)
    Q_PROPERTY(quint64 uniqueTileSize     READ uniqueTileSize                       NOTIFY uniqueTileSizeChanged)
    Q_PROPERTY(QString uniqueTileSizeStr  READ uniqueTileSizeStr                    NOTIFY uniqueTileSizeChanged)
    Q_PROPERTY(quint32 savedTileCount     READ savedTileCount                       NOTIFY savedTileCountChanged)
    Q_PROPERTY(QString savedTileCountStr  READ savedTileCountStr                    NOTIFY savedTileCountChanged)
    Q_PROPERTY(quint64 savedTileSize      READ savedTileSize                        NOTIFY savedTileSizeChanged)
    Q_PROPERTY(QString savedTileSizeStr   READ savedTileSizeStr                     NOTIFY savedTileSizeChanged)
    Q_PROPERTY(QString downloadStatus     READ downloadStatus                       NOTIFY savedTileSizeChanged)
    Q_PROPERTY(bool    complete           READ complete                             NOTIFY completeChanged)
    Q_PROPERTY(bool    deleting           READ deleting                             NOTIFY deletingChanged)
    Q_PROPERTY(bool    downloading        READ downloading                          NOTIFY downloadingChanged)
    Q_PROPERTY(bool    waitingForServer   READ waitingForServer                     NOTIFY waitingForServerChanged)
    Q_PROPERTY(quint32 errorCount         READ errorCount                           NOTIFY errorCountChanged)
    Q_PROPERTY(QString errorCountStr      READ errorCountStr                        NOTIFY errorCountChanged)
    Q_PROPERTY(bool    selected           READ selected           WRITE setSelected NOTIFY selectedChanged)
    // clang-format on

public:
    explicit QGCCachedTileSet(const QString& name, QObject* parent = nullptr);
    ~QGCCachedTileSet();

    /// The request that downloads a pending tile of an offline tile set. The tile carries its
    /// provider's cache id, which is not the map id tile requests go by.
    static QNetworkRequest downloadRequest(const QGCTile& tile);

    /// Saves a tile of this set that was downloaded, which counts as saved once the tile cache has it. One that cannot
    /// be used is counted as an error.
    /// @param hash of the tile in the download list
    void tileDownloaded(const QString& hash, QByteArray image);

    Q_INVOKABLE void createDownloadTask();
    Q_INVOKABLE void resumeDownloadTask();
    /// Stops the download at once: pending tiles are dropped and the outstanding replies aborted
    /// unanswered, which are no errors of the set. Only tiles that the tile cache was given before are still saved.
    Q_INVOKABLE void cancelDownloadTask();

    const QString& name() const { return _name; }
    const QString& mapTypeStr() const { return _mapTypeStr; }

    double topleftLat() const { return _topleftLat; }
    double topleftLon() const { return _topleftLon; }
    double bottomRightLat() const { return _bottomRightLat; }
    double bottomRightLon() const { return _bottomRightLon; }

    quint32 totalTileCount() const { return _totalTileCount; }
    QString totalTileCountStr() const;
    quint64 totalTilesSize() const { return _totalTileSize; }
    QString totalTilesSizeStr() const;
    quint32 uniqueTileCount() const { return _uniqueTileCount; }
    QString uniqueTileCountStr() const;
    quint64 uniqueTileSize() const { return _uniqueTileSize; }
    QString uniqueTileSizeStr() const;
    quint32 savedTileCount() const { return _savedTileCount; }
    QString savedTileCountStr() const;
    quint64 savedTileSize() const { return _savedTileSize; }
    QString savedTileSizeStr() const;

    QString downloadStatus() const;
    int minZoom() const { return _minZoom; }
    int maxZoom() const { return _maxZoom; }
    const QDateTime& creationDate() const { return _creationDate; }
    quint64 id() const { return _id; }
    const QString& type() const { return _type; }
    bool complete() const { return (_defaultSet || (_totalTileCount <= _savedTileCount)); }
    bool defaultSet() const { return _defaultSet; }

    /// True if the set holds terrain elevation tiles, which are not pictures a map can show
    bool elevation() const;
    /// False if the provider of the map does not allow offline tile sets. Earlier versions made such sets
    bool downloadable() const;
    bool deleting() const { return _deleting; }
    bool downloading() const { return _downloading; }
    /// True while the download makes no requests because the server asked for a pause (TileServerPauses)
    bool waitingForServer() const { return _waitingForServer; }
    quint32 errorCount() const { return _errorCount; }
    QString errorCountStr() const;
    bool selected() const { return _selected; }

    void setManager(QGCMapEngineManager* mgr) { _manager = mgr; }

    /// For unit tests: the monitor to ask in place of TerrainDataMonitor::instance()
    void setDataMonitor(TerrainDataMonitor* monitor) { _dataMonitor = monitor; }

    /// For unit tests: the network manager to download with, in place of one of its own. The caller
    /// keeps ownership: set it before a download starts, and keep it alive until the set's
    /// downloads have ended.
    void setNetworkManager(QNetworkAccessManager* networkManager) { _networkManager = networkManager; }
    void setSelected(bool sel);
    void setName(const QString& name)
    {
        if (name != _name) {
            _name = name;
            emit nameChanged();
        }
    }

    void setMapTypeStr(const QString& typeStr) { _mapTypeStr = typeStr; }
    void setTopleftLat(double lat) { _topleftLat = lat; }
    void setTopleftLon(double lon) { _topleftLon = lon; }
    void setBottomRightLat(double lat) { _bottomRightLat = lat; }
    void setBottomRightLon(double lon) { _bottomRightLon = lon; }

    void setUniqueTileCount(quint32 num)
    {
        if (num != _uniqueTileCount) {
            _uniqueTileCount = num;
            emit uniqueTileCountChanged();
        }
    }
    void setTotalTileCount(quint32 num)
    {
        if (num != _totalTileCount) {
            _totalTileCount = num;
            emit totalTileCountChanged();
        }
    }
    void setSavedTileCount(quint32 num)
    {
        if (num != _savedTileCount) {
            _savedTileCount = num;
            emit savedTileCountChanged();
        }
    }
    void setUniqueTileSize(quint64 size)
    {
        if (size != _uniqueTileSize) {
            _uniqueTileSize = size;
            emit uniqueTileSizeChanged();
        }
    }
    void setTotalTileSize(quint64 size)
    {
        if (size != _totalTileSize) {
            _totalTileSize = size;
            emit totalTilesSizeChanged();
        }
    }
    void setSavedTileSize(quint64 size)
    {
        if (size != _savedTileSize) {
            _savedTileSize = size;
            emit savedTileSizeChanged();
        }
    }

    void setMinZoom(int zoom) { _minZoom = zoom; }
    void setMaxZoom(int zoom) { _maxZoom = zoom; }
    void setCreationDate(const QDateTime& date) { _creationDate = date; }
    void setId(quint64 id) { _id = id; }
    void setType(const QString& type) { _type = type; }
    void setDefaultSet(bool def) { _defaultSet = def; }
    void setDeleting(bool del)
    {
        if (del != _deleting) {
            _deleting = del;
            emit deletingChanged();
        }
    }
    void setDownloading(bool down)
    {
        if (down != _downloading) {
            _downloading = down;
            emit downloadingChanged();
        }
    }
    void setErrorCount(quint32 count)
    {
        if (count != _errorCount) {
            _errorCount = count;
            emit errorCountChanged();
        }
    }

signals:
    void deletingChanged();
    void downloadingChanged();
    void waitingForServerChanged();
    void totalTileCountChanged();
    void uniqueTileCountChanged();
    void uniqueTileSizeChanged();
    void totalTilesSizeChanged();
    void savedTileCountChanged();
    void savedTileSizeChanged();
    void completeChanged();
    void errorCountChanged();
    void selectedChanged();
    void nameChanged();

private slots:
    void _tileListFetched(const QQueue<QGCTile*>& tiles);
    void _networkReplyFinished();
    void _networkReplyError(QNetworkReply::NetworkError error);

private:
    /// True if the download has to wait: tiles whose provider has a data version are not fetched
    /// before that version is checked (TerrainDataMonitor). The download then goes on, or ends
    /// if the check fails.
    bool _awaitDataVersionCheck();
    void _prepareDownload();
    /// False if there is no address to ask for the next tile: it is then done with
    bool _requestNextTile();
    /// Ends the download before its tiles are done with, and tells the user why. It can be resumed.
    void _stopDownload(const QString& reason, const QString& title);
    /// True if the next request has to wait for its turn, as the server asked for a pause. The download then goes on.
    bool _waitForServer();
    void _setWaitingForServer(bool waiting);
    /// Puts a tile that was not downloaded back in the queue, unless it has failed for good or too often
    bool _requestAgain(const QString& hash, bool serverAskedToWait, bool failsForGood);
    /// For a reply that ends with no hash to take it off the list by: the download is done only
    /// once no reply is listed
    void _forgetReply(const QNetworkReply* reply);
    /// A downloaded tile that cannot be saved: an error like one the network reports, so that the
    /// download goes on and ends as incomplete
    void _tileUnusable(const QString& hash);
    void _tileMissing(const QString& hash);
    void _updateTileState(const QString& hash, QGCTile::TileState state);
    void _saveTile(const QString& type, const QString& hash, const QByteArray& image, const QString& format);
    void _tileSaved(qsizetype size);
    /// Ends the download if no data may be saved: its tiles would be lost
    bool _stopIfPersistenceDisabled();
    /// Takes the tiles that the server does not have out of the set, which is complete without them. If the server
    /// sends none at all they count as errors, as its address is probably wrong.
    void _settleMissingTiles();
    /// For a download that got nothing but missing tiles: asks for a tile that the set has already, which tells a server
    /// that has no more tiles from one that sends none. The download is then done.
    void _checkServerWithSavedTile();
    void _requestSavedTile(const QGCTile& tile);
    void _doneWithDownload();

    QString _name;
    QString _mapTypeStr;
    QString _type = QStringLiteral("Invalid");
    quint64 _id = 0;
    double _topleftLat = 0.;
    double _topleftLon = 0.;
    double _bottomRightLat = 0.;
    double _bottomRightLon = 0.;
    quint32 _totalTileCount = 0;
    quint64 _totalTileSize = 0;
    quint32 _uniqueTileCount = 0;
    quint64 _uniqueTileSize = 0;
    quint32 _savedTileCount = 0;
    quint64 _savedTileSize = 0;
    quint32 _errorCount = 0;
    int _connectionFailures = 0;     ///< in a row, requests that did not reach the server
    quint32 _missingTileCount = 0;   ///< of this download, those that the server does not have
    bool _serverSendsTiles = false;  ///< it has sent one in this download
    int _minZoom = 3;
    int _maxZoom = 3;
    bool _defaultSet = false;
    bool _deleting = false;
    bool _downloading = false;
    bool _noMoreTiles = false;
    bool _batchRequested = false;
    bool _selected = false;
    int _pendingSaves = 0;        ///< tiles of this download that the tile cache has yet to answer for
    int _cancelledDownloads = 0;  ///< tells an answer that a cancelled download asked for from one of this download
    bool _requestHeld = false;    ///< TileServerPauses calls back when the next request can go
    bool _waitingForServer = false;
    QDateTime _creationDate;

    QHash<QString, QNetworkReply*> _replies QGC_GUARDED_BY(_repliesMutex);
    QGCMutex _repliesMutex;
    QQueue<QGCTile*> _tilesToDownload;
    QHash<QString, QGCTile> _requestedTiles;  ///< by hash, those that _replies are of
    QHash<QString, int> _failedAttempts;      ///< by hash, for the tiles that are asked for again
    QGCMapEngineManager* _manager = nullptr;
    TerrainDataMonitor* _dataMonitor = nullptr;
    QNetworkAccessManager* _networkManager = nullptr;

    static constexpr int kTileBatchSize = 256;
    static constexpr int kMaxAttempts = 3;  ///< requests for a tile that keep failing, as with a server error
    /// QNetworkAccessManager queues the requests it receives, and for HTTP on desktop platforms executes 6 in
    /// parallel for one host/port combination
    static constexpr int kConcurrentDownloads = 6;
    /// The connection is taken for lost once all requests of two rounds failed to reach the server
    static constexpr int kMaxConnectionFailures = 2 * kConcurrentDownloads;
    /// Attribute of a tile's download request, read back from its reply: the tile's hash
    static constexpr QNetworkRequest::Attribute kHashAttribute = QNetworkRequest::User;
};
