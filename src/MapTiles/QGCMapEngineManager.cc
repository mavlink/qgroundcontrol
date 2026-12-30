#include "QGCMapEngineManager.h"

#include <utility>

#include <QtCore/QApplicationStatic>
#include <QtCore/QDir>
#include <QtCore/QDirIterator>
#include <QtCore/QFileInfo>
#include <QtCore/QRegularExpression>
#include <QtCore/QSettings>
#include <QtCore/QStandardPaths>
#include <QtCore/QStorageInfo>
#include <QtCore/QTemporaryDir>
#include <QtGui/QTextDocumentFragment>
#include <QtPositioning/QGeoCoordinate>
#include <QtQml/QQmlEngine>

#include "AppMessages.h"
#include "AppSettings.h"
#include "Compression.h"
#include "CompressionJob.h"
#include "ElevationMapProvider.h"
#include "Fact.h"
#include "FlightMapSettings.h"
#include "GenericMapProvider.h"
#include "MapSuppliers.h"
#include "QGCCachedTileSet.h"
#include "QGCFileHelper.h"
#include "QGCFormat.h"
#include "QGCLoggingCategory.h"
#include "QGCMapEngine.h"
#include "QGCMapTasks.h"
#include "QGCMapUrlEngine.h"
#include "QmlObjectListModel.h"
#include "SettingsManager.h"

using namespace Qt::StringLiterals;

QGC_LOGGING_CATEGORY(QGCMapEngineManagerLog, "MapTiles.QGCMapEngineManager")

Q_APPLICATION_STATIC(QGCMapEngineManager, qgcMapEngineManagerInstance);

namespace {

/// Whether the name of an archive entry is that of a tile database
bool isTileDatabaseName(const QString& name)
{
    const QFileInfo info(name);
    // macOS adds a "._" file with the metadata of each file to the archives it makes
    if (info.fileName().startsWith("._"_L1)) {
        return false;
    }
    const QString suffix = info.suffix().toLower();
    return (suffix == QLatin1StringView(AppSettings::tilesetFileExtension)) || (suffix == "db"_L1) || (suffix == "sqlite"_L1) || (suffix == "mbtiles"_L1);
}

}  // namespace

QGCMapEngineManager* QGCMapEngineManager::instance()
{
    return qgcMapEngineManagerInstance();
}

QGCMapEngineManager::QGCMapEngineManager(QObject* parent)
    : QObject(parent)
    , _tileSets(new QmlObjectListModel(this))
    , _mapSuppliers(new MapSuppliers(nullptr, this))
{
    qCDebug(QGCMapEngineManagerLog) << this;

    (void) qmlRegisterUncreatableType<QGCMapEngineManager>("QGroundControl.QGCMapEngineManager", 1, 0, "QGCMapEngineManager", "Reference only");

    (void) connect(getQGCMapEngine(), &QGCMapEngine::updateTotals, this, &QGCMapEngineManager::_updateTotals, Qt::UniqueConnection);

    (void) connect(getQGCMapEngine(), &QGCMapEngine::importedAttributionsChanged, this, &QGCMapEngineManager::_updateImportedAttribution);
    _updateImportedAttribution();

    (void) connect(_mapSuppliers, &MapSuppliers::listFetched, this, &QGCMapEngineManager::mapSuppliersChanged);

    _repairMapSettings();
    _updateChosenMap();
    FlightMapSettings* const settings = SettingsManager::instance()->flightMapSettings();
    (void) connect(settings->mapProvider(), &Fact::rawValueChanged, this, &QGCMapEngineManager::_updateChosenMap);
    (void) connect(settings->mapType(), &Fact::rawValueChanged, this, &QGCMapEngineManager::_updateChosenMap);
}

QGCMapEngineManager::~QGCMapEngineManager()
{
    _tileSets->clear();

    qCDebug(QGCMapEngineManagerLog) << this;
}

void QGCMapEngineManager::updateForCurrentView(double lon0, double lat0, double lon1, double lat1, int minZoom, int maxZoom, const QString& mapName)
{
    _topleftLat = lat0;
    _topleftLon = lon0;
    _bottomRightLat = lat1;
    _bottomRightLon = lon1;
    _minZoom = minZoom;
    _maxZoom = maxZoom;

    _imageSet.clear();
    _elevationSet.clear();

    for (int z = minZoom; z <= maxZoom; z++) {
        const QGCTileSet set = UrlFactory::getTileCount(z, lon0, lat0, lon1, lat1, mapName);
        _imageSet += set;
    }

    if (_fetchElevation) {
        // Every zoom of the QGC terrain tiles: GeoMap renders from the lower ones around the
        // area, and the highest is the one elevation is read from
        const QString elevationType = QString::fromLatin1(QGCTerrainElevationProvider::kProviderKey);
        for (int z = 0; z <= QGCTerrainElevationProvider::kMaxZoom; z++) {
            _elevationSet += UrlFactory::getTileCount(z, lon0, lat0, lon1, lat1, elevationType);
        }
    }

    emit tileCountChanged();
    emit tileSizeChanged();

    qCDebug(QGCMapEngineManagerLog) << lat0 << lon0 << lat1 << lon1 << minZoom << maxZoom;
}

QString QGCMapEngineManager::tileCountStr() const
{
    return QGC::numberToString(_imageSet.tileCount + _elevationSet.tileCount);
}

QString QGCMapEngineManager::tileSizeStr() const
{
    return QGC::bigSizeToString(_imageSet.tileSize + _elevationSet.tileSize);
}

void QGCMapEngineManager::loadTileSets()
{
    _fetchTileSets(false /* anew */);
}

void QGCMapEngineManager::_reloadTileSets()
{
    _fetchTileSets(true /* anew */);
}

void QGCMapEngineManager::removeDeletedTileSets(const QList<quint64>& setIDs)
{
    for (const quint64 setID : setIDs) {
        _tileSetDeleted(setID);
    }
}

QGCCachedTileSet* QGCMapEngineManager::_listedTileSet(quint64 setID) const
{
    for (int i = 0; i < _tileSets->count(); i++) {
        QGCCachedTileSet* const set = qobject_cast<QGCCachedTileSet*>(_tileSets->get(i));
        if (set && (set->id() == setID)) {
            return set;
        }
    }
    return nullptr;
}

void QGCMapEngineManager::_fetchTileSets(bool anew)
{
    if (anew && (_tileSets->count() > 0)) {
        _tileSets->clear();
        emit tileSetsChanged();
    }

    QGCFetchTileSetTask* task = new QGCFetchTileSetTask();
    (void) connect(task, &QGCFetchTileSetTask::tileSetFetched, this, [this](QGCCachedTileSet* tileSet) {
        QGCCachedTileSet* const listed = _listedTileSet(tileSet->id());
        if (listed) {
            // The page, and an editor open on the set, are bound to the listed object. It is
            // brought up to date in place of being replaced, unless it is downloading: then it
            // counts for itself, and a replacement would show neither the download nor its progress.
            if (!listed->downloading()) {
                listed->setTotalTileCount(tileSet->totalTileCount());
                listed->setTotalTileSize(tileSet->totalTilesSize());
                listed->setSavedTileCount(tileSet->savedTileCount());
                listed->setSavedTileSize(tileSet->savedTileSize());
                listed->setUniqueTileCount(tileSet->uniqueTileCount());
                listed->setUniqueTileSize(tileSet->uniqueTileSize());
                emit listed->completeChanged();
            }
            delete tileSet;
        } else {
            _tileSetFetched(tileSet);
        }
    });
    (void) connect(task, &QGCMapTask::error, this, &QGCMapEngineManager::taskError);
    if (!getQGCMapEngine()->addTask(task)) {
        task->deleteLater();
    }
}

void QGCMapEngineManager::_tileSetFetched(QGCCachedTileSet* tileSet)
{
    if (tileSet->type() == QStringLiteral("Invalid")) {
        tileSet->setMapTypeStr(QStringLiteral("Various"));
    }

    tileSet->setManager(this);
    _tileSets->append(tileSet);
    emit tileSetsChanged();
}

void QGCMapEngineManager::startDownload(const QString& name, const QString& mapType)
{
    if (_imageSet.tileSize > 0) {
        QGCCachedTileSet* const set = new QGCCachedTileSet(name);
        set->setMapTypeStr(mapType);
        set->setTopleftLat(_topleftLat);
        set->setTopleftLon(_topleftLon);
        set->setBottomRightLat(_bottomRightLat);
        set->setBottomRightLon(_bottomRightLon);
        set->setMinZoom(_minZoom);
        set->setMaxZoom(_maxZoom);
        set->setTotalTileSize(_imageSet.tileSize);
        set->setTotalTileCount(static_cast<quint32>(_imageSet.tileCount));
        set->setType(mapType);

        QGCCreateTileSetTask* task = new QGCCreateTileSetTask(set);
        (void) connect(task, &QGCCreateTileSetTask::tileSetSaved, this, &QGCMapEngineManager::_tileSetSaved);
        (void) connect(task, &QGCMapTask::error, this, &QGCMapEngineManager::taskError);
        if (!getQGCMapEngine()->addTask(task)) {
            task->deleteLater();
        }
    } else {
        qCWarning(QGCMapEngineManagerLog) << "No Tiles to save";
    }

    const int mapid = UrlFactory::getMapIdFromProviderType(mapType);
    if (_fetchElevation && !UrlFactory::isElevation(mapid)) {
        QGCCachedTileSet* const set = new QGCCachedTileSet(name + QStringLiteral(" Elevation"));
        const QString elevationType = QString::fromLatin1(QGCTerrainElevationProvider::kProviderKey);
        set->setMapTypeStr(elevationType);
        set->setTopleftLat(_topleftLat);
        set->setTopleftLon(_topleftLon);
        set->setBottomRightLat(_bottomRightLat);
        set->setBottomRightLon(_bottomRightLon);
        set->setMinZoom(0);
        set->setMaxZoom(QGCTerrainElevationProvider::kMaxZoom);
        set->setTotalTileSize(_elevationSet.tileSize);
        set->setTotalTileCount(static_cast<quint32>(_elevationSet.tileCount));
        set->setType(elevationType);

        QGCCreateTileSetTask* task = new QGCCreateTileSetTask(set);
        (void) connect(task, &QGCCreateTileSetTask::tileSetSaved, this, &QGCMapEngineManager::_tileSetSaved);
        (void) connect(task, &QGCMapTask::error, this, &QGCMapEngineManager::taskError);
        if (!getQGCMapEngine()->addTask(task)) {
            task->deleteLater();
        }
    }
}

void QGCMapEngineManager::_tileSetSaved(QGCCachedTileSet* set)
{
    qCDebug(QGCMapEngineManagerLog) << "New tile set saved (" << set->name() << "). Starting download...";

    _tileSets->append(set);
    emit tileSetsChanged();
    if (_tileSetNetworkManager) {
        set->setNetworkManager(_tileSetNetworkManager);
    }
    set->createDownloadTask();
}

void QGCMapEngineManager::saveSetting(const QString& key, const QString& value)
{
    QSettings settings;
    settings.beginGroup(kQmlOfflineMapKeyName);
    settings.setValue(key, value);
}

QString QGCMapEngineManager::loadSetting(const QString& key, const QString& defaultValue)
{
    QSettings settings;
    settings.beginGroup(kQmlOfflineMapKeyName);
    return settings.value(key, defaultValue).toString();
}

QStringList QGCMapEngineManager::mapTypeList(const QString& provider)
{
    // A map is named "<provider> <type>"
    const QString prefix = provider + u' ';
    const QStringList maps = _imageryMapList();
    QStringList types;
    for (const QString& map : maps) {
        if (map.startsWith(prefix)) {
            types.append(map.sliced(prefix.size()));
        }
    }
    return types;
}

int QGCMapEngineManager::maximumZoom(const QString& mapType)
{
    const SharedMapProvider provider = UrlFactory::getMapProviderFromProviderType(mapType);
    return provider ? provider->maximumZoom() : QGC_MAX_MAP_ZOOM;
}

QString QGCMapEngineManager::mapAttribution(const QString& mapType)
{
    const SharedMapProvider provider = UrlFactory::getMapProviderFromProviderType(mapType);
    return provider ? provider->attribution() : QString();
}

QString QGCMapEngineManager::mapAttributionAt(const QString& mapType, const QGeoCoordinate& center, double zoomLevel, const QSizeF& viewportSize)
{
    const SharedMapProvider provider = UrlFactory::getMapProviderFromProviderType(mapType);
    if (!provider) {
        return QString();
    }
    const QUrl listUrl = provider->supplierListUrl();
    const QStringList suppliers = listUrl.isEmpty() ? QStringList() : _mapSuppliers->suppliersAt(listUrl, center, zoomLevel, viewportSize);
    return suppliers.isEmpty() ? provider->attribution() : provider->attributionOf(suppliers);
}

QString QGCMapEngineManager::terrainAttribution()
{
    return mapAttribution(QString::fromLatin1(QGCTerrainElevationProvider::kProviderKey));
}

QString QGCMapEngineManager::importedMap()
{
    return QString::fromLatin1(ImportedMapProvider::kProviderKey);
}

void QGCMapEngineManager::_updateImportedAttribution()
{
    QStringList credits;
    for (const QString& html : getQGCMapEngine()->importedAttributions()) {
        const QString credit = QTextDocumentFragment::fromHtml(html).toPlainText().remove(QChar::ObjectReplacementCharacter).simplified();
        if (!credit.isEmpty() && !credits.contains(credit)) {
            credits.append(credit);
        }
    }
    const QString attribution = credits.join(" | "_L1);
    if (attribution != _importedAttribution) {
        _importedAttribution = attribution;
        emit importedAttributionChanged();
    }
}

QString QGCMapEngineManager::_mapOfSettings()
{
    FlightMapSettings* const settings = SettingsManager::instance()->flightMapSettings();
    const QString provider = settings->mapProvider()->rawValue().toString();
    // Without types, the setting still has the one of the provider before
    return mapTypeList(provider).isEmpty() ? provider : (provider + u' ' + settings->mapType()->rawValue().toString());
}

void QGCMapEngineManager::_repairMapSettings()
{
    Fact* const providerFact = SettingsManager::instance()->flightMapSettings()->mapProvider();
    if (providerFact->rawValue().toString() == "Street"_L1) {
        providerFact->setRawValue(QStringLiteral("OpenStreetMap"));
    }
    if (_imageryMapList().contains(_mapOfSettings())) {
        return;
    }

    Fact* const typeFact = SettingsManager::instance()->flightMapSettings()->mapType();
    const QStringList types = mapTypeList(providerFact->rawValue().toString());
    if (types.isEmpty()) {
        providerFact->setRawValue(providerFact->rawDefaultValue());
        typeFact->setRawValue(typeFact->rawDefaultValue());
    } else {
        typeFact->setRawValue(types.constFirst());
    }
}

void QGCMapEngineManager::_updateChosenMap()
{
    const QString map = _mapOfSettings();
    if ((map != _chosenMap) && _imageryMapList().contains(map)) {
        _chosenMap = map;
        emit chosenMapChanged();
    }
}

void QGCMapEngineManager::deleteTileSet(QGCCachedTileSet* tileSet)
{
    if (!tileSet) {
        // QML passes null for a set that was deleted while its confirmation was open
        return;
    }

    qCDebug(QGCMapEngineManagerLog) << "Deleting tile set" << tileSet->name();

    if (tileSet->defaultSet()) {
        // The offline tile sets, and their downloads, are left alone
        tileSet->setDeleting(true);

        QGCClearCacheTask* task = new QGCClearCacheTask();
        (void) connect(task, &QGCClearCacheTask::cacheCleared, tileSet, [tileSet]() { tileSet->setDeleting(false); });
        // Brings the listed sets up to date in place: a set that is downloading stays the one that shows it
        (void) connect(task, &QGCClearCacheTask::cacheCleared, this, &QGCMapEngineManager::loadTileSets);
        (void) connect(task, &QGCMapTask::error, tileSet, [tileSet]() { tileSet->setDeleting(false); });
        (void) connect(task, &QGCMapTask::error, this, &QGCMapEngineManager::taskError);
        if (!getQGCMapEngine()->addTask(task)) {
            task->deleteLater();
        }
    } else {
        // Stopped before the deletion is queued: a reply that answered in between would save its
        // tile into the set's row after that is gone
        tileSet->cancelDownloadTask();
        tileSet->setDeleting(true);

        QGCDeleteTileSetTask* task = new QGCDeleteTileSetTask(tileSet->id());
        (void) connect(task, &QGCDeleteTileSetTask::tileSetDeleted, this, &QGCMapEngineManager::_tileSetDeleted);
        (void) connect(task, &QGCMapTask::error, this, &QGCMapEngineManager::taskError);
        if (!getQGCMapEngine()->addTask(task)) {
            task->deleteLater();
        }
    }
}

void QGCMapEngineManager::renameTileSet(QGCCachedTileSet* tileSet, const QString& newName)
{
    int idx = 1;
    QString name = newName;
    while (findName(name)) {
        name = QString("%1 (%2)").arg(newName).arg(idx++);
    }

    qCDebug(QGCMapEngineManagerLog) << "Renaming tile set" << tileSet->name() << "to" << name;
    tileSet->setName(name);
    emit tileSet->nameChanged();

    QGCRenameTileSetTask* task = new QGCRenameTileSetTask(tileSet->id(), name);
    (void) connect(task, &QGCMapTask::error, this, &QGCMapEngineManager::taskError);
    if (!getQGCMapEngine()->addTask(task)) {
        task->deleteLater();
    }
}

void QGCMapEngineManager::_tileSetDeleted(quint64 setID)
{
    for (int i = 0; i < _tileSets->count(); i++) {
        QGCCachedTileSet* set = qobject_cast<QGCCachedTileSet*>(_tileSets->get(i));
        if (set && (set->id() == setID)) {
            const bool imported = set->mapTypeStr() == importedMap();
            (void) _tileSets->removeAt(i);
            delete set;
            emit tileSetsChanged();
            if (imported) {
                QGCMapEngine* const mapEngine = getQGCMapEngine();
                emit mapEngine->tilesChanged(importedMap());
            }
            break;
        }
    }
}

void QGCMapEngineManager::taskError(QGCMapTask::TaskType type, const QString& error)
{
    QString task;
    switch (type) {
    case QGCMapTask::TaskType::taskFetchTileSets:
        task = tr("Fetch Tile Set");
        break;
    case QGCMapTask::TaskType::taskCreateTileSet:
        task = tr("Create Tile Set");
        break;
    case QGCMapTask::TaskType::taskGetTileDownloadList:
        task = tr("Get Tile Download List");
        break;
    case QGCMapTask::TaskType::taskUpdateTileDownloadState:
        task = tr("Update Tile Download Status");
        break;
    case QGCMapTask::TaskType::taskDeleteTileSet:
        task = tr("Delete Tile Set");
        break;
    case QGCMapTask::TaskType::taskClearCache:
        task = tr("Clear Tile Cache");
        break;
    case QGCMapTask::TaskType::taskExport:
        task = tr("Export Tile Sets");
        break;
    default:
        task = tr("Database Error");
        break;
    }

    const QString serror = tr("Error in task: %1\nError description:\n%2").arg(task, error);

    setErrorMessage(serror);

    qCWarning(QGCMapEngineManagerLog) << "type:" << type << "error:" << error;
}

void QGCMapEngineManager::_updateTotals(quint32 totaltiles, quint64 totalsize, quint32 defaulttiles, quint64 defaultsize)
{
    for (int i = 0; i < _tileSets->count(); i++) {
        QGCCachedTileSet* const set = qobject_cast<QGCCachedTileSet*>(_tileSets->get(i));
        if (set && set->defaultSet()) {
            set->setSavedTileSize(totalsize);
            set->setSavedTileCount(totaltiles);
            set->setUniqueTileSize(defaultsize);
            set->setUniqueTileCount(defaulttiles);
            set->setTotalTileCount(defaulttiles);
            set->setTotalTileSize(defaultsize);
            return;
        }
    }
}

bool QGCMapEngineManager::findName(const QString& name) const
{
    for (int i = 0; i < _tileSets->count(); i++) {
        const QGCCachedTileSet* const set = qobject_cast<const QGCCachedTileSet*>(_tileSets->get(i));
        if (set && (set->name() == name)) {
            return true;
        }
    }

    return false;
}

void QGCMapEngineManager::selectAll()
{
    for (int i = 0; i < _tileSets->count(); i++) {
        QGCCachedTileSet* const set = qobject_cast<QGCCachedTileSet*>(_tileSets->get(i));
        if (set) {
            set->setSelected(true);
        }
    }
}

void QGCMapEngineManager::selectNone()
{
    for (int i = 0; i < _tileSets->count(); i++) {
        QGCCachedTileSet* const set = qobject_cast<QGCCachedTileSet*>(_tileSets->get(i));
        if (set) {
            set->setSelected(false);
        }
    }
}

int QGCMapEngineManager::selectedCount() const
{
    int count = 0;

    for (int i = 0; i < _tileSets->count(); i++) {
        const QGCCachedTileSet* const set = qobject_cast<const QGCCachedTileSet*>(_tileSets->get(i));
        if (set && set->selected()) {
            count++;
        }
    }

    return count;
}

bool QGCMapEngineManager::importSets(const QString& path)
{
    // Without a signal, which would open the error dialog. The same error as last time is then reported again
    _errorMessage.clear();
    if ((_importAction == ImportAction::ActionImporting) || (_importAction == ImportAction::ActionExporting)) {
        setErrorMessage(tr("Another import or export is in progress"));
        return false;
    }
    setImportAction(ImportAction::ActionNone);

    if (path.isEmpty()) {
        return false;
    }

    if (Compression::isArchiveFile(path)) {
        return importArchive(path);
    }

    setImportAction(ImportAction::ActionImporting);
    return _startImport(path);
}

bool QGCMapEngineManager::exportSets(const QString& path)
{
    setImportAction(ImportAction::ActionNone);
    // Without a signal, which would open the error dialog. The same error as last time is then reported again
    _errorMessage.clear();

    if (path.isEmpty()) {
        return false;
    }

    QList<TileSetRecord> records;

    for (int i = 0; i < _tileSets->count(); i++) {
        QGCCachedTileSet* const set = qobject_cast<QGCCachedTileSet*>(_tileSets->get(i));
        if (set && set->selected()) {
            TileSetRecord rec;
            rec.setID = set->id();
            rec.name = set->name();
            rec.mapTypeStr = set->mapTypeStr();
            rec.topleftLat = set->topleftLat();
            rec.topleftLon = set->topleftLon();
            rec.bottomRightLat = set->bottomRightLat();
            rec.bottomRightLon = set->bottomRightLon();
            rec.minZoom = set->minZoom();
            rec.maxZoom = set->maxZoom();
            rec.type = UrlFactory::cacheIdFromProviderType(set->type());
            rec.numTiles = set->totalTileCount();
            rec.defaultSet = set->defaultSet();
            rec.date = set->creationDate().toSecsSinceEpoch();
            records.append(rec);
        }
    }

    if (records.isEmpty()) {
        return false;
    }

    // Some file dialogs return the name as it was typed, and the import dialog lists only files with the extension
    QString exportPath = path;
    if (QFileInfo(path).suffix().compare(QLatin1StringView(AppSettings::tilesetFileExtension), Qt::CaseInsensitive) != 0) {
        exportPath += u'.' + QLatin1StringView(AppSettings::tilesetFileExtension);
        // The dialog asked about replacing the file with the typed name, not this one
        if (QFileInfo::exists(exportPath)) {
            setErrorMessage(tr("The file %1 already exists. Export to another name.").arg(exportPath));
            return false;
        }
    }

    setImportAction(ImportAction::ActionExporting);

    QGCExportTileTask* task = new QGCExportTileTask(records, exportPath);
    (void) connect(task, &QGCExportTileTask::actionCompleted, this, &QGCMapEngineManager::_actionCompleted);
    (void) connect(task, &QGCExportTileTask::actionProgress, this, &QGCMapEngineManager::setActionProgress);
    return _startAction(task);
}

bool QGCMapEngineManager::_startImport(const QString& path, const std::shared_ptr<QTemporaryDir>& extractionDir)
{
    const bool replace = _importReplace;
    if (replace) {
        // The sets go, and an imported one can get the id that a download would go on saving its tiles under
        for (int i = 0; i < _tileSets->count(); i++) {
            QGCCachedTileSet* const set = qobject_cast<QGCCachedTileSet*>(_tileSets->get(i));
            if (set && set->downloading()) {
                _downloadsStoppedForImport.append(set);
                set->cancelDownloadTask();
            }
        }
    }

    QGCImportTileTask* const task = new QGCImportTileTask(path, replace);
    (void) connect(task, &QGCImportTileTask::tilesLeftOut, this, &QGCMapEngineManager::_importLeftOutTiles);
    (void) connect(task, &QGCImportTileTask::actionCompleted, this, &QGCMapEngineManager::_importCompleted);
    if (extractionDir) {
        // The extraction was the first half
        (void) connect(task, &QGCImportTileTask::actionProgress, this, [this](int percentage) { setActionProgress(50 + (percentage / 2)); });
        // Holds the directory for as long as the task exists
        (void) connect(task, &QObject::destroyed, task, [extractionDir]() {});
    } else {
        (void) connect(task, &QGCImportTileTask::actionProgress, this, &QGCMapEngineManager::setActionProgress);
    }
    return _startAction(task);
}

bool QGCMapEngineManager::_startAction(QGCMapTask* task)
{
    (void) connect(task, &QGCMapTask::error, this, &QGCMapEngineManager::_actionFailed);
    if (getQGCMapEngine()->addTask(task)) {
        return true;
    }
    task->deleteLater();
    // Unless the task has already reported why
    if (_importAction != ImportAction::ActionDone) {
        _endActionWithError(tr("The map cache is not available"));
    }
    return false;
}

void QGCMapEngineManager::_endActionWithError(const QString& message)
{
    setErrorMessage(message);
    setImportAction(ImportAction::ActionDone);
    _resumeDownloadsStoppedForImport();
}

void QGCMapEngineManager::_resumeDownloadsStoppedForImport()
{
    const QList<QPointer<QGCCachedTileSet>> stopped = std::exchange(_downloadsStoppedForImport, {});
    for (const QPointer<QGCCachedTileSet>& set : stopped) {
        if (set && !set->deleting()) {
            set->resumeDownloadTask();
        }
    }
}

void QGCMapEngineManager::_importLeftOutTiles(quint64 count, const QStringList& setNames)
{
    QStringList parts;
    if (count > 0) {
        parts.append((count == 1) ? tr("Skipped one incompatible tile.") : tr("Skipped %1 incompatible tiles.").arg(count));
    }
    if (!setNames.isEmpty()) {
        parts.append(tr("The following tile sets were skipped: %1.").arg(setNames.join(QStringLiteral(", "))));
    }
    parts.append(tr("Some map providers are no longer available or the terrain data version could not be verified. Download any missing terrain again."));
    QGC::showAppMessage(parts.join(QStringLiteral(" ")), tr("Tiles Not Imported"));
}

void QGCMapEngineManager::_actionCompleted()
{
    setImportAction(ImportAction::ActionDone);
}

void QGCMapEngineManager::_importCompleted(bool replaced, const QSet<int>& importedTypes)
{
    setImportAction(ImportAction::ActionDone);
    _downloadsStoppedForImport.clear();

    if (replaced) {
        _reloadTileSets();
    } else {
        loadTileSets();  // keeps the listed sets, of which one can be downloading
    }
    QGCMapEngine* const mapEngine = getQGCMapEngine();
    // Replacement also removes tiles from maps absent from the file.
    for (const SharedMapProvider& provider : UrlFactory::getProviders()) {
        if (replaced || importedTypes.contains(provider->cacheId())) {
            emit mapEngine->tilesChanged(provider->getMapName());
        }
    }
}

void QGCMapEngineManager::_actionFailed(QGCMapTask::TaskType type, const QString& error)
{
    taskError(type, error);
    setImportAction(ImportAction::ActionDone);
    _resumeDownloadsStoppedForImport();
}

QString QGCMapEngineManager::getUniqueName() const
{
    int count = 1;
    while (true) {
        const QString name = QStringLiteral("Tile Set ") + QString::asprintf("%03d", count++);
        if (!findName(name)) {
            return name;
        }
    }
}

QStringList QGCMapEngineManager::mapList()
{
    QStringList types;
    for (const SharedMapProvider& provider : UrlFactory::getProviders()) {
        if (!provider->isElevationProvider() && provider->allowsOfflineDownload()) {
            types.append(provider->getMapName());
        }
    }
    return types;
}

QStringList QGCMapEngineManager::_imageryMapList()
{
    QStringList maps;
    for (const SharedMapProvider& provider : UrlFactory::getProviders()) {
        if (!provider->isElevationProvider()) {
            maps.append(provider->getMapName());
        }
    }
    return maps;
}

QStringList QGCMapEngineManager::mapProviderList()
{
    QStringList mapStringList = _imageryMapList();
    static const QRegularExpression providerType = QRegularExpression(uR"(^([^\ ]*) (.*)$)"_s);
    (void) mapStringList.replaceInStrings(providerType, "\\1");
    (void) mapStringList.removeDuplicates();

    return mapStringList;
}

bool QGCMapEngineManager::importArchive(const QString& archivePath)
{
    if (archivePath.isEmpty()) {
        setErrorMessage(tr("No archive path specified"));
        return false;
    }

    if (!QFile::exists(archivePath)) {
        setErrorMessage(tr("Archive file not found: %1").arg(archivePath));
        return false;
    }

    if (!Compression::isArchiveFile(archivePath)) {
        setErrorMessage(tr("Not a supported archive format: %1").arg(archivePath));
        return false;
    }

    if (_importAction == ImportAction::ActionImporting) {
        setErrorMessage(tr("Import already in progress"));
        return false;
    }

    // Not the temporary directory, which Linux can hold in memory: a tile database can be larger than that
    const QString cacheDir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    (void) QGCFileHelper::ensureDirectoryExists(cacheDir);
    // Owned by the extraction and then by the import task, so that it is removed however they end
    const auto extractionDir = std::make_shared<QTemporaryDir>(QDir(cacheDir).filePath(QStringLiteral("qgc_tiles_XXXXXX")));
    if (!extractionDir->isValid()) {
        setErrorMessage(tr("Could not create temporary directory"));
        return false;
    }

    setImportAction(ImportAction::ActionImporting);
    setActionProgress(0);

    const auto filter = [](const Compression::ArchiveEntry& entry) { return !entry.isDirectory && isTileDatabaseName(entry.name); };
    const BackgroundJob* const job = CompressionJob::startExtraction(
        this, archivePath, extractionDir->path(), {.filter = filter},
        [this, extractionDir](const Compression::Outcome& outcome) { _handleExtractionFinished(outcome, extractionDir); });
    connect(job, &BackgroundJob::progressChanged, this, &QGCMapEngineManager::_handleExtractionProgress);
    return true;
}

void QGCMapEngineManager::_handleExtractionProgress(qreal progress)
{
    setActionProgress(static_cast<int>(progress * 50.0));
}

void QGCMapEngineManager::_handleExtractionFinished(const Compression::Outcome& outcome, const std::shared_ptr<QTemporaryDir>& extractionDir)
{
    if (!outcome) {
        _endActionWithError(outcome.description());
        return;
    }

    QString dbPath;
    QDirIterator it(extractionDir->path(), QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    if (it.hasNext()) {
        dbPath = it.next();
    }
    if (it.hasNext()) {
        _endActionWithError(tr("The archive holds more than one tile database. Import them one at a time."));
        return;
    }

    if (dbPath.isEmpty()) {
        _endActionWithError((outcome.skippedEntries > 0) ? tr("The tile database in the archive was skipped because of its name or type. Rename it and create the archive again.")
                                                         : tr("No tile database found in archive"));
        return;
    }

    qCDebug(QGCMapEngineManagerLog) << "Found tile database:" << dbPath;
    (void) _startImport(dbPath, extractionDir);
}
