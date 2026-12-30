#include "FactValueGrid.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QSettings>

#include "AppMessages.h"
#include "InstrumentValueData.h"
#include "MultiVehicleManager.h"
#include "QGCCorePlugin.h"
#include "QGCMAVLink.h"
#include "QmlObjectListModel.h"
#include "Vehicle.h"

FactValueGridLayouts* FactValueGridLayouts::instance()
{
    static FactValueGridLayouts layouts;
    return &layouts;
}

QStringList FactValueGrid::_iconNames;

QList<FactValueGrid*> FactValueGrid::_vehicleCardInstanceList;

FactValueGrid::FactValueGrid(QQuickItem* parent)
    : QQuickItem(parent)
    , _columns(new QmlObjectListModel(this))
    , _fontSizeNames({
          QCoreApplication::translate("FactValueGrid", "Default"),
          QCoreApplication::translate("FactValueGrid", "Small"),
          QCoreApplication::translate("FactValueGrid", "Medium"),
          QCoreApplication::translate("FactValueGrid", "Large"),
      })
{
    if (_iconNames.isEmpty()) {
        QDir iconDir(":/InstrumentValueIcons/");
        _iconNames = iconDir.entryList();
    }
}

void FactValueGrid::componentComplete(void)
{
    QQuickItem::componentComplete();

    connect(this, &FactValueGrid::fontSizeChanged, this, &FactValueGrid::_saveSettings);

    if (_specificVehicleForCard) {
        _vehicleCardInstanceList.append(this);
        _initForNewVehicle(_specificVehicleForCard);
    } else {
        // We are not tracking a specific vehicle so we need to track the active vehicle or offline editing vehicle if not active vehicle
        auto multiVehicleManager = MultiVehicleManager::instance();
        connect(multiVehicleManager, &MultiVehicleManager::activeVehicleChanged, this, &FactValueGrid::_activeVehicleChanged);
        _activeVehicle = multiVehicleManager->activeVehicle();
        if (!_activeVehicle) {
            _activeVehicle = multiVehicleManager->offlineEditingVehicle();
        }
        _initForNewVehicle(_activeVehicle);
    }
}

QList<FactValueGrid::LayoutFact> FactValueGrid::layoutFacts(const QString& settingsGroup)
{
    MultiVehicleManager* const multiVehicleManager = MultiVehicleManager::instance();
    Vehicle* vehicle = multiVehicleManager->activeVehicle();
    if (!vehicle) {
        vehicle = multiVehicleManager->offlineEditingVehicle();
    }
    if (!vehicle) {
        return {};
    }

    // A layout loads into a grid, which the core plugin fills with the defaults: one that is never shown.
    FactValueGrid grid;
    grid._settingsGroup = settingsGroup;
    grid._activeVehicle = vehicle;
    grid._resetFromSettings();

    QList<LayoutFact> facts;
    for (int colIndex = 0; colIndex < grid._columns->count(); colIndex++) {
        const QmlObjectListModel* const column = grid._columns->value<const QmlObjectListModel*>(colIndex);
        for (int rowIndex = 0; rowIndex < column->count(); rowIndex++) {
            const InstrumentValueData* const value = column->value<InstrumentValueData*>(rowIndex);
            if (value->fact()) {
                facts.append({value->factGroupName(), value->factName()});
            }
        }
    }
    return facts;
}

void FactValueGrid::_initForNewVehicle(Vehicle* vehicle)
{
    if (!vehicle) {
        qCritical() << "FactValueGrid::_initForNewVehicle: vehicle is NULL";
        return;
    }

    connect(vehicle, &Vehicle::vehicleTypeChanged, this, &FactValueGrid::_resetFromSettings);
    _resetFromSettings();
}

void FactValueGrid::_deinitVehicle(Vehicle* vehicle)
{
    disconnect(vehicle, &Vehicle::vehicleTypeChanged, this, &FactValueGrid::_resetFromSettings);
}

void FactValueGrid::_activeVehicleChanged(Vehicle* activeVehicle)
{
    if (!_activeVehicle) {
        qCritical() << "FactValueGrid::_activeVehicleChanged: _activeVehicle is NULL";
    }

    if (_activeVehicle) {
        _deinitVehicle(_activeVehicle);
        _activeVehicle = nullptr;
    }

    if (!activeVehicle) {
        activeVehicle = MultiVehicleManager::instance()->offlineEditingVehicle();
    }
    _activeVehicle = activeVehicle;
    _initForNewVehicle(activeVehicle);
}

FactValueGrid::~FactValueGrid()
{
    _vehicleCardInstanceList.removeAll(this);
}

QGCMAVLinkTypes::VehicleClass_t FactValueGrid::vehicleClass(void) const
{
    return QGCMAVLink::vehicleClass(currentVehicle()->vehicleType());
}

void FactValueGrid::resetToDefaults(void)
{
    QSettings settings;
    settings.remove(_settingsGroup);
    _resetFromSettings();
}

void FactValueGrid::createDefaultSettings()
{
#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
    setFontSize(DefaultFontSize);
#else
    setFontSize(MediumFontSize);
#endif

    const auto type = vehicleClass();
    const bool showAirspeed = type == QGCMAVLink::VehicleClassFixedWing || type == QGCMAVLink::VehicleClassVTOL || type == QGCMAVLink::VehicleClassAirship;
    const int columnCount = _specificVehicleForCard ? 2 : (showAirspeed ? 4 : 3);
    for (int i = 0; i < columnCount; ++i) {
        (void) appendColumn();
    }
    if (!_specificVehicleForCard) {
        appendRow();
    }

    const auto setValue = [this](int column, int row, const QString& name, const QString& icon, const QString& label = {}) {
        auto* const value = _columns->value<QmlObjectListModel*>(column)->value<InstrumentValueData*>(row);
        value->setFact(InstrumentValueData::vehicleFactGroupName, name);
        value->setIcon(icon);
        value->setText(label.isEmpty() ? value->fact()->shortDescription() : label);
        return value;
    };

    setValue(0, 0, QStringLiteral("AltitudeRelative"), QStringLiteral("arrow-thick-up.svg"));
    if (_specificVehicleForCard) {
        if (showAirspeed) {
            setValue(1, 0, QStringLiteral("AirSpeed"), {}, QStringLiteral("AirSpd"));
        } else {
            setValue(1, 0, QStringLiteral("GroundSpeed"), QStringLiteral("arrow-simple-right.svg"));
        }
        return;
    }

    setValue(0, 1, QStringLiteral("DistanceToHome"), QStringLiteral("bookmark copy 3.svg"));
    setValue(1, 0, QStringLiteral("ClimbRate"), QStringLiteral("arrow-simple-up.svg"));
    setValue(1, 1, QStringLiteral("GroundSpeed"), QStringLiteral("arrow-simple-right.svg"));
    if (showAirspeed) {
        setValue(2, 0, QStringLiteral("AirSpeed"), {}, QStringLiteral("AirSpd"));
        setValue(2, 1, QStringLiteral("ThrottlePct"), {}, QStringLiteral("Thr"));
    }
    setValue(columnCount - 1, 0, QStringLiteral("FlightTime"), QStringLiteral("timer.svg"))->setShowUnits(false);
    setValue(columnCount - 1, 1, QStringLiteral("FlightDistance"), QStringLiteral("travel-walk.svg"));
}

QString FactValueGrid::_pascalCase(const QString& text)
{
    return text[0].toUpper() + text.right(text.length() - 1);
}

void FactValueGrid::setFontSize(FontSize fontSize)
{
    if (fontSize != _fontSize) {
        _fontSize = fontSize;
        emit fontSizeChanged(fontSize);
    }
}

void FactValueGrid::_saveValueData(QSettings& settings, InstrumentValueData* value)
{
    settings.setValue(_textKey, value->text());
    settings.setValue(_showUnitsKey, value->showUnits());
    settings.setValue(_iconKey, value->icon());
    settings.setValue(_rangeTypeKey, value->rangeType());

    if (value->rangeType() != InstrumentValueData::NoRangeInfo) {
        settings.setValue(_rangeValuesKey, value->rangeValues());
    }

    switch (value->rangeType()) {
    case InstrumentValueData::NoRangeInfo:
        break;
    case InstrumentValueData::ColorRange:
        settings.setValue(_rangeColorsKey, value->rangeColors());
        break;
    case InstrumentValueData::OpacityRange:
        settings.setValue(_rangeOpacitiesKey, value->rangeOpacities());
        break;
    case InstrumentValueData::IconSelectRange:
        settings.setValue(_rangeIconsKey, value->rangeIcons());
        break;
    }

    settings.setValue(_factGroupNameKey, value->factGroupName());
    settings.setValue(_factNameKey, value->factName());
}

void FactValueGrid::_loadValueData(QSettings& settings, InstrumentValueData* value)
{
    QString factName = settings.value(_factNameKey).toString();
    if (!factName.isEmpty()) {
        value->setFact(settings.value(_factGroupNameKey).toString(), factName);
    }

    value->setText(settings.value(_textKey).toString());
    value->setShowUnits(settings.value(_showUnitsKey, true).toBool());
    value->setIcon(settings.value(_iconKey).toString());
    value->setRangeType(settings.value(_rangeTypeKey, InstrumentValueData::NoRangeInfo).value<InstrumentValueData::RangeType>());

    if (value->rangeType() != InstrumentValueData::NoRangeInfo) {
        value->setRangeValues(settings.value(_rangeValuesKey).value<QVariantList>());
    }
    switch (value->rangeType()) {
    case InstrumentValueData::NoRangeInfo:
        break;
    case InstrumentValueData::ColorRange:
        value->setRangeColors(settings.value(_rangeColorsKey).value<QVariantList>());
        break;
    case InstrumentValueData::OpacityRange:
        value->setRangeOpacities(settings.value(_rangeOpacitiesKey).value<QVariantList>());
        break;
    case InstrumentValueData::IconSelectRange:
        value->setRangeIcons(settings.value(_rangeIconsKey).value<QVariantList>());
        break;
    }
}

void FactValueGrid::_connectSaveSignals(InstrumentValueData* value)
{
    connect(value, &InstrumentValueData::factNameChanged, this, &FactValueGrid::_saveSettings);
    connect(value, &InstrumentValueData::factGroupNameChanged, this, &FactValueGrid::_saveSettings);
    connect(value, &InstrumentValueData::textChanged, this, &FactValueGrid::_saveSettings);
    connect(value, &InstrumentValueData::showUnitsChanged, this, &FactValueGrid::_saveSettings);
    connect(value, &InstrumentValueData::iconChanged, this, &FactValueGrid::_saveSettings);
    connect(value, &InstrumentValueData::rangeTypeChanged, this, &FactValueGrid::_saveSettings);
    connect(value, &InstrumentValueData::rangeValuesChanged, this, &FactValueGrid::_saveSettings);
    connect(value, &InstrumentValueData::rangeColorsChanged, this, &FactValueGrid::_saveSettings);
    connect(value, &InstrumentValueData::rangeOpacitiesChanged, this, &FactValueGrid::_saveSettings);
    connect(value, &InstrumentValueData::rangeIconsChanged, this, &FactValueGrid::_saveSettings);
}

void FactValueGrid::appendRow(void)
{
    for (int colIndex = 0; colIndex < _columns->count(); colIndex++) {
        QmlObjectListModel* list = _columns->value<QmlObjectListModel*>(colIndex);
        list->append(_createNewInstrumentValueWorker(list));
    }
    _rowCount++;
    emit rowCountChanged(_rowCount);
    _saveSettings();
}

void FactValueGrid::deleteLastRow(void)
{
    if (_rowCount <= 1) {
        return;
    }
    for (int colIndex = 0; colIndex < _columns->count(); colIndex++) {
        QmlObjectListModel* list = _columns->value<QmlObjectListModel*>(colIndex);
        list->removeAt(list->count() - 1)->deleteLater();
    }
    _rowCount--;
    emit rowCountChanged(_rowCount);
    _saveSettings();
}

QmlObjectListModel* FactValueGrid::appendColumn(void)
{
    QmlObjectListModel* newList = new QmlObjectListModel(_columns);
    _columns->append(newList);

    // If this is the first row then we automatically add the first column as well
    int cRowsToAdd = qMax(_rowCount, 1);
    for (int i = 0; i < cRowsToAdd; i++) {
        newList->append(_createNewInstrumentValueWorker(newList));
    }

    if (cRowsToAdd != _rowCount) {
        _rowCount = cRowsToAdd;
        emit rowCountChanged(_rowCount);
    }

    _saveSettings();

    return newList;
}

void FactValueGrid::deleteLastColumn(void)
{
    if (_columns->count() > 1) {
        _columns->removeAt(_columns->count() - 1)->deleteLater();
        _saveSettings();
    }
}

InstrumentValueData* FactValueGrid::_createNewInstrumentValueWorker(QObject* parent)
{
    InstrumentValueData* value = new InstrumentValueData(this, parent);
    value->setFact(InstrumentValueData::vehicleFactGroupName, "AltitudeRelative");
    value->setText(value->fact()->shortDescription());
    _connectSaveSignals(value);
    return value;
}

void FactValueGrid::_saveSettings(void)
{
    if (_preventSaveSettings) {
        return;
    }

    QSettings settings;
    QString groupNameFormat("%1-%2");

    settings.beginGroup(_settingsKey());
    settings.remove("");  // Remove any previous settings

    settings.setValue(_versionKey, 1);
    settings.setValue(_fontSizeKey, _fontSize);
    settings.setValue(_rowCountKey, _rowCount);

    settings.beginWriteArray(_columnsKey);
    for (int colIndex = 0; colIndex < _columns->count(); colIndex++) {
        QmlObjectListModel* columns = _columns->value<QmlObjectListModel*>(colIndex);

        settings.setArrayIndex(colIndex);
        settings.beginWriteArray(_rowsKey);

        for (int rowIndex = 0; rowIndex < columns->count(); rowIndex++) {
            InstrumentValueData* value = columns->value<InstrumentValueData*>(rowIndex);
            settings.setArrayIndex(rowIndex);
            _saveValueData(settings, value);
        }

        settings.endArray();
    }
    settings.endArray();

    emit FactValueGridLayouts::instance() -> saved(_settingsGroup);

    // If this settings change was set from a Vehicle card, this makes so the changes are
    // immediately applied to the other Vehicle cards.
    if (_specificVehicleForCard) {
        for (FactValueGrid* obj : _vehicleCardInstanceList) {
            if (obj != this) {
                obj->_resetFromSettings();
            }
        }
    }
}

QString FactValueGrid::_settingsKey(void)
{
    return QStringLiteral("%1-%2").arg(_settingsGroup).arg(vehicleClass());
}

void FactValueGrid::_resetFromSettings(void)
{
    _preventSaveSettings = true;

    _columns->deleteLater();

    _columns = new QmlObjectListModel(this);
    _rowCount = 0;

    QSettings settings;
    QString groupNameFormat("%1-%2");

    if (settings.childGroups().contains(_settingsKey())) {
        // Load from settings
        settings.beginGroup(_settingsKey());

        int version = settings.value(_versionKey, 0).toInt();
        if (version != 1) {
            QGC::showAppMessage(tr("Settings version %1 for %2 is not supported. Setup will be reset to defaults.").arg(version).arg(_settingsGroup), tr("Load Settings"));
            settings.remove("");
            QGCCorePlugin::instance()->factValueGridCreateDefaultSettings(this);
        }
        _fontSize = settings.value(_fontSizeKey, DefaultFontSize).value<FontSize>();

        // Initial setup of empty items
        int cRows = settings.value(_rowCountKey).toInt();
        int cModelLists = settings.beginReadArray(_columnsKey);
        if (cModelLists && cRows) {
            appendColumn();
            for (int rowIndex = 1; rowIndex < cRows; rowIndex++) {
                appendRow();
            }
            for (int colIndex = 1; colIndex < cModelLists; colIndex++) {
                appendColumn();
            }
        }

        // Fill in the items from settings
        for (int colIndex = 0; colIndex < cModelLists; colIndex++) {
            settings.setArrayIndex(colIndex);
            int cItems = settings.beginReadArray(_rowsKey);
            for (int itemIndex = 0; itemIndex < cItems; itemIndex++) {
                QmlObjectListModel* list = _columns->value<QmlObjectListModel*>(colIndex);
                InstrumentValueData* value = list->value<InstrumentValueData*>(itemIndex);
                settings.setArrayIndex(itemIndex);
                _loadValueData(settings, value);
            }
            settings.endArray();
        }
        settings.endArray();
    } else {
        // Default settings are added directly to this FactValueGrid
        QGCCorePlugin::instance()->factValueGridCreateDefaultSettings(this);
    }

    emit columnsChanged(_columns);

    _preventSaveSettings = false;
}
