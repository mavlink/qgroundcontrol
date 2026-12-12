#pragma once

#include <QtQmlIntegration/QtQmlIntegration>

#include "QGCMapTaskBase.h"
#include "QGCTileSet.h"

class QGCCachedTileSet;
class QGCImportTileTask;
class QGCCompressionJob;
class QGCNetworkAvailabilityMonitor;
class QNetworkAccessManager;
class QmlObjectListModel;

class QGCMapEngineManager : public QObject
{
    Q_OBJECT
    // QML_ELEMENT
    // QML_UNCREATABLE("")
    Q_MOC_INCLUDE("QmlObjectListModel.h")
    Q_MOC_INCLUDE("QGCCachedTileSet.h")

    // clang-format off
    Q_PROPERTY(QStringList mapList         READ mapList         CONSTANT)
    Q_PROPERTY(QStringList mapProviderList READ mapProviderList CONSTANT)

    Q_PROPERTY(bool                fetchElevation MEMBER _fetchElevation                       NOTIFY fetchElevationChanged)
    Q_PROPERTY(bool                importReplace  MEMBER _importReplace                        NOTIFY importReplaceChanged)
    Q_PROPERTY(ImportAction        importAction   READ   importAction    WRITE setImportAction NOTIFY importActionChanged)
    Q_PROPERTY(int                 actionProgress READ   actionProgress                        NOTIFY actionProgressChanged)
    Q_PROPERTY(int                 selectedCount  READ   selectedCount                         NOTIFY selectedCountChanged)
    Q_PROPERTY(QmlObjectListModel* tileSets       READ   tileSets                              NOTIFY tileSetsChanged)
    Q_PROPERTY(QString             errorMessage   READ   errorMessage                          NOTIFY errorMessageChanged)
    Q_PROPERTY(bool                networkAvailable READ   networkAvailable                    NOTIFY networkAvailableChanged)
    Q_PROPERTY(QString             tileCountStr   READ   tileCountStr                          NOTIFY tileCountChanged)
    Q_PROPERTY(QString             tileSizeStr    READ   tileSizeStr                           NOTIFY tileSizeChanged)
    Q_PROPERTY(quint64             tileCount      READ   tileCount                             NOTIFY tileCountChanged)
    Q_PROPERTY(quint64             tileSize       READ   tileSize                              NOTIFY tileSizeChanged)
    // clang-format on

public:
    explicit QGCMapEngineManager(QObject* parent = nullptr);
    ~QGCMapEngineManager();
    static QGCMapEngineManager* instance();

    enum class ImportAction
    {
        ActionNone,
        ActionImporting,
        ActionExporting,
        ActionDone,
    };
    Q_ENUM(ImportAction)

    Q_INVOKABLE bool exportSets(const QString& path = QString());
    Q_INVOKABLE bool findName(const QString& name) const;
    Q_INVOKABLE bool importSets(const QString& path = QString());

    /// Import tile sets from an archive file (.zip, .tar.gz, etc.)
    /// If the path is an archive, it will be extracted first, then imported.
    /// @param archivePath Path to the archive file
    /// @return true if import/extraction started successfully
    Q_INVOKABLE bool importArchive(const QString& archivePath);
    Q_INVOKABLE QString getUniqueName() const;
    Q_INVOKABLE void deleteTileSet(QGCCachedTileSet* tileSet);
    /// Loads the tile sets. One that is listed already keeps its object, which the page and an
    /// open editor are bound to: it is brought up to date, unless it is downloading.
    Q_INVOKABLE void loadTileSets();
    Q_INVOKABLE void renameTileSet(QGCCachedTileSet* tileSet, const QString& newName);

    Q_INVOKABLE void resetAction() { setImportAction(ImportAction::ActionNone); }

    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void selectNone();
    Q_INVOKABLE void startDownload(const QString& name, const QString& mapType);
    Q_INVOKABLE void updateForCurrentView(double lon0, double lat0, double lon1, double lat1, int minZoom, int maxZoom,
                                          const QString& mapName);

    Q_INVOKABLE static QString loadSetting(const QString& key, const QString& defaultValue);
    Q_INVOKABLE static QStringList mapTypeList(const QString& provider);
    Q_INVOKABLE static void saveSetting(const QString& key, const QString& value);

    /// Drops from the list the tile sets that the tile cache deleted for their data version
    void removeDeletedTileSets(const QList<quint64>& setIDs);

#ifdef QGC_UNITTEST_BUILD
    /// Test seam: the network manager handed to tile sets this manager creates (startDownload), so
    /// UI tests download from canned replies instead of the real tile providers
    void setTileSetNetworkManagerForTest(QNetworkAccessManager* networkManager)
    {
        _tileSetNetworkManager = networkManager;
    }
#endif

    ImportAction importAction() const { return _importAction; }

    int actionProgress() const { return _actionProgress; }

    int selectedCount() const;

    QmlObjectListModel* tileSets() { return _tileSets; }

    QString errorMessage() const { return _errorMessage; }

    /// False only when the platform reports that the host has no network route.
    /// Unknown backend state is treated as available, like the underlying monitor.
    bool networkAvailable() const;

    QString tileCountStr() const;
    QString tileSizeStr() const;

    quint64 tileCount() const { return (_imageSet.tileCount + _elevationSet.tileCount); }

    quint64 tileSize() const { return (_imageSet.tileSize + _elevationSet.tileSize); }

    void setActionProgress(int percentage)
    {
        if (percentage != _actionProgress) {
            _actionProgress = percentage;
            emit actionProgressChanged();
        }
    }

    void setErrorMessage(const QString& error)
    {
        if (error != _errorMessage) {
            _errorMessage = error;
            emit errorMessageChanged();
        }
    }

    void setImportAction(ImportAction action)
    {
        if (action != _importAction) {
            _importAction = action;
            emit importActionChanged();
        }
    }

    static QStringList mapList();
    static QStringList mapProviderList();

signals:
    void actionProgressChanged();
    void errorMessageChanged();
    void networkAvailableChanged(bool available);
    void fetchElevationChanged();
    void freeDiskSpaceChanged();
    void importActionChanged();
    void importReplaceChanged();
    void selectedCountChanged();
    void tileCountChanged();
    void tileSetsChanged();
    void tileSizeChanged();

public slots:
    void taskError(QGCMapTask::TaskType type, const QString& error);

private slots:
    void _actionCompleted();

    void _actionProgressHandler(int percentage) { setActionProgress(percentage); }

    void _importLeftOutTiles(quint64 count, const QStringList& setNames);

    void _resetCompleted() { _reloadTileSets(); }

    void _tileSetDeleted(quint64 setID);
    void _tileSetFetched(QGCCachedTileSet* tileSets);
    void _tileSetSaved(QGCCachedTileSet* set);
    void _updateTotals(quint32 totaltiles, quint64 totalsize, quint32 defaulttiles, quint64 defaultsize);
    void _handleExtractionProgress(qreal progress);
    void _handleExtractionFinished(bool success);

private:
    /// @param anew true to list new objects for every set, as when the cache was replaced or reset
    void _fetchTileSets(bool anew);
    /// Loads every tile set anew: for when their ids no longer stand for the same sets
    void _reloadTileSets();
    QGCCachedTileSet* _listedTileSet(quint64 setID) const;
    /// An import of a tile cache file, connected as every import is. Not queued yet.
    QGCImportTileTask* _newImportTask(const QString& path);

    QmlObjectListModel* _tileSets = nullptr;
    QGCTileSet _imageSet;
    QGCTileSet _elevationSet;
    ImportAction _importAction = ImportAction::ActionNone;
    double _topleftLat = 0.;
    double _topleftLon = 0.;
    double _bottomRightLat = 0.;
    double _bottomRightLon = 0.;
    int _minZoom = 0;
    int _maxZoom = 0;
    int _actionProgress = 0;
    quint64 _setID = UINT64_MAX;
    QString _errorMessage;
    bool _fetchElevation = true;
    bool _importReplace = false;
    QGCCompressionJob* _extractionJob = nullptr;
    QString _extractionOutputDir;
    QNetworkAccessManager* _tileSetNetworkManager = nullptr;  ///< Test seam, see setTileSetNetworkManagerForTest
    QGCNetworkAvailabilityMonitor* _networkMonitor = nullptr;

    static constexpr const char* kQmlOfflineMapKeyName = "QGCOfflineMap";
};
