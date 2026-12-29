#pragma once

#include <memory>

#include <QtCore/QList>
#include <QtCore/QPointer>
#include <QtCore/QSet>
#include <QtCore/QSizeF>
#include <QtQmlIntegration/qqmlintegration.h>

#include "QGCMapTaskBase.h"
#include "QGCTileSet.h"

class MapSuppliers;
class QGCCachedTileSet;
class QGCImportTileTask;
namespace Compression {

struct Outcome;

}
class QGeoCoordinate;
class QNetworkAccessManager;
class QTemporaryDir;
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
    Q_PROPERTY(QString     importedMap     READ importedMap     CONSTANT)

    Q_PROPERTY(bool                fetchElevation MEMBER _fetchElevation                       NOTIFY fetchElevationChanged)
    Q_PROPERTY(bool                importReplace  MEMBER _importReplace                        NOTIFY importReplaceChanged)
    Q_PROPERTY(ImportAction        importAction   READ   importAction    WRITE setImportAction NOTIFY importActionChanged)
    Q_PROPERTY(int                 actionProgress READ   actionProgress                        NOTIFY actionProgressChanged)
    Q_PROPERTY(int                 selectedCount  READ   selectedCount                         NOTIFY selectedCountChanged)
    Q_PROPERTY(QmlObjectListModel* tileSets       READ   tileSets                              NOTIFY tileSetsChanged)
    Q_PROPERTY(QString             terrainAttribution READ terrainAttribution                CONSTANT)
    Q_PROPERTY(QString             importedAttribution READ importedAttribution              NOTIFY importedAttributionChanged)
    Q_PROPERTY(QString             chosenMap      READ   chosenMap                             NOTIFY chosenMapChanged)
    Q_PROPERTY(QString             errorMessage   READ   errorMessage                          NOTIFY errorMessageChanged)
    Q_PROPERTY(QString             tileCountStr   READ   tileCountStr                          NOTIFY tileCountChanged)
    Q_PROPERTY(QString             tileSizeStr    READ   tileSizeStr                           NOTIFY tileSizeChanged)
    Q_PROPERTY(quint64             tileCount      READ   tileCount                             NOTIFY tileCountChanged)
    Q_PROPERTY(quint64             imageTileCount     READ imageTileCount                    NOTIFY tileCountChanged)
    Q_PROPERTY(quint64             elevationTileCount READ elevationTileCount                NOTIFY tileCountChanged)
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

    /// Exports the selected tile sets to a file. A path without the extension of tile sets gets it.
    /// @return true if the export started
    Q_INVOKABLE bool exportSets(const QString& path = QString());
    Q_INVOKABLE bool findName(const QString& name) const;
    Q_INVOKABLE bool importSets(const QString& path = QString());

    /// Imports the tile database in an archive, which must hold exactly one. importSets() calls it for an archive.
    /// @return true if the extraction started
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
    Q_INVOKABLE void updateForCurrentView(double lon0, double lat0, double lon1, double lat1, int minZoom, int maxZoom, const QString& mapName);

    Q_INVOKABLE static QString loadSetting(const QString& key, const QString& defaultValue);
    /// The types of a provider's maps. None for a provider whose only map has the provider's name.
    Q_INVOKABLE static QStringList mapTypeList(const QString& provider);
    /// The deepest zoom level that a map has tiles of
    Q_INVOKABLE static int maximumZoom(const QString& mapType);
    /// The credit to show on a map, see MapProvider::attribution. That of importedMap is importedAttribution
    Q_INVOKABLE static QString mapAttribution(const QString& mapType);
    /// The credit to show on a map around \a center. It names the suppliers of the data of that area where they are known:
    /// ask again after mapSuppliersChanged.
    Q_INVOKABLE QString mapAttributionAt(const QString& mapType, const QGeoCoordinate& center, double zoomLevel, const QSizeF& viewportSize);
    Q_INVOKABLE static void saveSetting(const QString& key, const QString& value);

    /// Drops from the list the tile sets that the tile cache deleted for their data version
    void removeDeletedTileSets(const QList<quint64>& setIDs);

#ifdef QGC_UNITTEST_BUILD
    /// Test seam: the network manager handed to tile sets this manager creates (startDownload), so
    /// UI tests download from canned replies instead of the real tile providers
    void setTileSetNetworkManagerForTest(QNetworkAccessManager* networkManager) { _tileSetNetworkManager = networkManager; }
#endif

    MapSuppliers* mapSuppliers() const { return _mapSuppliers; }

    ImportAction importAction() const { return _importAction; }

    int actionProgress() const { return _actionProgress; }

    int selectedCount() const;

    QmlObjectListModel* tileSets() { return _tileSets; }

    /// Name of the map that the user chose. The settings hold it as a provider and a type, which are set one after the
    /// other: while they name no map, the one chosen before stays.
    QString chosenMap() const { return _chosenMap; }

    /// The credit to show on a map that draws the relief
    static QString terrainAttribution();

    /// Name of the map of the tiles imported from MBTiles files
    static QString importedMap();
    /// The credit to show on importedMap: those of all imported files, as it shows the tiles of every one
    const QString& importedAttribution() const { return _importedAttribution; }

    QString errorMessage() const { return _errorMessage; }

    QString tileCountStr() const;
    QString tileSizeStr() const;

    quint64 imageTileCount() const { return _imageSet.tileCount; }

    quint64 elevationTileCount() const { return _elevationSet.tileCount; }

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

    /// The maps whose tiles can be downloaded
    static QStringList mapList();
    static QStringList mapProviderList();

signals:
    void actionProgressChanged();
    void chosenMapChanged();
    void errorMessageChanged();
    void fetchElevationChanged();
    void freeDiskSpaceChanged();
    void importActionChanged();
    void importedAttributionChanged();
    void mapSuppliersChanged();
    void importReplaceChanged();
    void selectedCountChanged();
    void tileCountChanged();
    void tileSetsChanged();
    void tileSizeChanged();

public slots:
    void taskError(QGCMapTask::TaskType type, const QString& error);

private slots:
    void _actionCompleted();
    /// An import or export ended with an error
    void _actionFailed(QGCMapTask::TaskType type, const QString& error);

    void _importLeftOutTiles(quint64 count, const QStringList& setNames);

    void _tileSetDeleted(quint64 setID);
    void _tileSetFetched(QGCCachedTileSet* tileSets);
    void _tileSetSaved(QGCCachedTileSet* set);
    void _updateTotals(quint32 totaltiles, quint64 totalsize, quint32 defaulttiles, quint64 defaultsize);
    void _handleExtractionProgress(qreal progress);

private:
    /// The maps that can be shown: every one but the elevation
    static QStringList _imageryMapList();
    /// Name of the map of the provider and type in the settings, which may be of none
    static QString _mapOfSettings();
    /// Makes saved settings that name no map name one: the first of their provider, or else the default. In
    /// earlier versions the provider of OpenStreetMap was "Street".
    static void _repairMapSettings();
    void _updateChosenMap();
    void _updateImportedAttribution();
    /// @param anew true to list new objects for every set, as when the cache was replaced or reset
    void _fetchTileSets(bool anew);
    /// Loads every tile set anew: for when their ids no longer stand for the same sets
    void _reloadTileSets();
    QGCCachedTileSet* _listedTileSet(quint64 setID) const;
    void _handleExtractionFinished(const Compression::Outcome& outcome, const std::shared_ptr<QTemporaryDir>& extractionDir);
    /// Queues the import of a tile cache file
    /// @param extractionDir Directory that the file was extracted into, removed once the import has ended
    bool _startImport(const QString& path, const std::shared_ptr<QTemporaryDir>& extractionDir = {});
    /// Queues the task of an import or export. The action ends with an error if it cannot be queued, or fails
    bool _startAction(QGCMapTask* task);
    void _endActionWithError(const QString& message);
    /// For an import that failed, and so left the tile sets in place
    void _resumeDownloadsStoppedForImport();
    /// @param replaced true if the imported sets took the place of all others, false if they were added
    void _importCompleted(bool replaced, const QSet<int>& importedTypes);

    QmlObjectListModel* _tileSets = nullptr;
    MapSuppliers* const _mapSuppliers;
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
    QString _chosenMap;
    QString _importedAttribution;
    QString _errorMessage;
    bool _fetchElevation = true;
    bool _importReplace = false;
    QList<QPointer<QGCCachedTileSet>> _downloadsStoppedForImport;
    QNetworkAccessManager* _tileSetNetworkManager = nullptr;  ///< Test seam, see setTileSetNetworkManagerForTest

    static constexpr const char* kQmlOfflineMapKeyName = "QGCOfflineMap";
};
