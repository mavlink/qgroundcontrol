#include "FixedWingLandingComplexItem.h"

#include <QtCore/QJsonArray>

#include "FlightPathSegment.h"
#include "JsonParsing.h"
#include "MissionController.h"
#include "MissionItem.h"
#include "PlanMasterController.h"
#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(FixedWingLandingComplexItemLog, "Plan.FixedWingLandingComplexItem")

FixedWingLandingComplexItem::FixedWingLandingComplexItem(PlanMasterController* masterController, bool flyView)
    : LandingComplexItem(masterController, flyView)
    , _metaDataMap(FactMetaData::createMapFromJsonFile(QStringLiteral(":/json/FWLandingPattern.FactMetaData.json"), this))
    , _landingDistanceFact(settingsGroup, _metaDataMap[finalApproachToLandDistanceName])
    , _finalApproachAltitudeFact(settingsGroup, _metaDataMap[finalApproachAltitudeName])
    , _useDoChangeSpeedFact(settingsGroup, _metaDataMap[useDoChangeSpeedName])
    , _finalApproachSpeedFact(settingsGroup, _metaDataMap[finalApproachSpeedName])
    , _loiterRadiusFact(settingsGroup, _metaDataMap[loiterRadiusName])
    , _loiterClockwiseFact(settingsGroup, _metaDataMap[loiterClockwiseName])
    , _landingHeadingFact(settingsGroup, _metaDataMap[landingHeadingName])
    , _landingAltitudeFact(settingsGroup, _metaDataMap[landingAltitudeName])
    , _glideSlopeFact(settingsGroup, _metaDataMap[glideSlopeName])
    , _useLoiterToAltFact(settingsGroup, _metaDataMap[useLoiterToAltName])
    , _stopTakingPhotosFact(settingsGroup, _metaDataMap[stopTakingPhotosName])
    , _stopTakingVideoFact(settingsGroup, _metaDataMap[stopTakingVideoName])
    , _valueSetIsDistanceFact(settingsGroup, _metaDataMap[valueSetIsDistanceName])
{
    _editorQml = "qrc:/qml/QGroundControl/PlanView/FWLandingPatternEditor.qml";
    _isIncomplete = false;

    _init();

    connect(&_glideSlopeFact, &Fact::valueChanged, this, &FixedWingLandingComplexItem::_glideSlopeChanged);
    connect(&_valueSetIsDistanceFact, &Fact::rawValueChanged, this, &FixedWingLandingComplexItem::_setDirty);
    // The glide slope can differ from the actual one until distance is selected
    connect(&_valueSetIsDistanceFact, &Fact::rawValueChanged, this, &FixedWingLandingComplexItem::_recalcFromAltitudeChange);

    if (_valueSetIsDistanceFact.rawValue().toBool()) {
        _recalcFromHeadingAndDistanceChange();
    } else {
        _glideSlopeChanged();
    }
    setDirty(false);
}

QString FixedWingLandingComplexItem::patternName() const
{
    if (_masterController->missionController()->isFirstLandingComplexItem(this)) {
        return tr(canonicalName);
    } else {
        return tr("Alternate Landing");
    }
}

void FixedWingLandingComplexItem::save(QJsonArray& missionItems)
{
    QJsonObject saveObject = _save();

    saveObject[JsonParsing::jsonVersionKey] = 2;
    saveObject[VisualMissionItem::jsonTypeKey] = VisualMissionItem::jsonTypeComplexItemValue;
    saveObject[ComplexMissionItem::jsonComplexItemTypeKey] = jsonComplexItemTypeValue;
    saveObject[_jsonValueSetIsDistanceKey] = _valueSetIsDistanceFact.rawValue().toBool();

    missionItems.append(saveObject);
}

bool FixedWingLandingComplexItem::load(const QJsonObject& complexObject, int sequenceNumber, QString& errorString)
{
    QList<JsonParsing::KeyValidateInfo> keyInfoList = {
        {JsonParsing::jsonVersionKey, QJsonValue::Double, true},
    };
    if (!JsonParsing::validateKeys(complexObject, keyInfoList, errorString)) {
        return false;
    }

    int version = complexObject[JsonParsing::jsonVersionKey].toInt();
    if (version == 1) {
        _valueSetIsDistanceFact.setRawValue(true);
    } else if (version == 2) {
        QList<JsonParsing::KeyValidateInfo> v2KeyInfoList = {
            {_jsonValueSetIsDistanceKey, QJsonValue::Bool, true},
        };
        if (!JsonParsing::validateKeys(complexObject, v2KeyInfoList, errorString)) {
            _ignoreRecalcSignals = false;
            return false;
        }

        _valueSetIsDistanceFact.setRawValue(complexObject[_jsonValueSetIsDistanceKey].toBool());
    } else {
        errorString = tr("%1 complex item version %2 not supported").arg(jsonComplexItemTypeValue).arg(version);
        _ignoreRecalcSignals = false;
        return false;
    }

    return _load(complexObject, sequenceNumber, jsonComplexItemTypeValue, version == 1 /* useDeprecatedRelAltKeys */, errorString);
}

MissionItem* FixedWingLandingComplexItem::_createLandItem(int seqNum, bool altRel, double lat, double lon, double alt, QObject* parent)
{
    return new MissionItem(seqNum, MAV_CMD_NAV_LAND, altRel ? MAV_FRAME_GLOBAL_RELATIVE_ALT : MAV_FRAME_GLOBAL, 0.0, 0.0, 0.0, 0.0, lat, lon, alt,
                           true,   // autoContinue
                           false,  // isCurrentItem
                           parent);
}

void FixedWingLandingComplexItem::_glideSlopeChanged(void)
{
    if (_ignoreRecalcSignals) {
        return;
    }
    if (const std::optional<double> distance = _distanceFromGlideSlope()) {
        _landingDistanceFact.setRawValue(*distance);
    }
}

bool FixedWingLandingComplexItem::_keepsGlideSlope(void) const
{
    // A glide slope below its minimum comes from the altitudes, not from the user
    return !_valueSetIsDistanceFact.rawValue().toBool() && _glideSlopeFact.rawValue().toDouble() >= _glideSlopeFact.rawMin().toDouble();
}

std::optional<double> FixedWingLandingComplexItem::_distanceFromGlideSlope(void) const
{
    const double landingAltDifference = _finalApproachAltitudeFact.rawValue().toDouble() - _landingAltitudeFact.rawValue().toDouble();
    const double distance = landingAltDifference / qTan(qDegreesToRadians(_glideSlopeFact.rawValue().toDouble()));
    if (distance < _landingDistanceFact.rawMin().toDouble()) {
        return std::nullopt;
    }
    return distance;
}

void FixedWingLandingComplexItem::_recalcFromAltitudeChange(void)
{
    if (_keepsGlideSlope()) {
        _glideSlopeChanged();
    } else {
        LandingComplexItem::_recalcFromAltitudeChange();
    }
}

void FixedWingLandingComplexItem::_updateGlideSlope(void)
{
    // Without a usable descent the glide slope stays, so the next usable altitude still gets the one the user chose
    if (!_keepsGlideSlope() || _distanceFromGlideSlope()) {
        _calcGlideSlope();
    }
}

void FixedWingLandingComplexItem::_calcGlideSlope(void)
{
    double landingAltDifference = _finalApproachAltitudeFact.rawValue().toDouble() - _landingAltitudeFact.rawValue().toDouble();
    double landingDistance = _landingDistanceFact.rawValue().toDouble();

    _glideSlopeFact.setRawValue(qRadiansToDegrees(qAtan(landingAltDifference / landingDistance)));
}

bool FixedWingLandingComplexItem::_isValidLandItem(const MissionItem& missionItem)
{
    if (missionItem.command() != MAV_CMD_NAV_LAND || !(missionItem.frame() == MAV_FRAME_GLOBAL_RELATIVE_ALT || missionItem.frame() == MAV_FRAME_GLOBAL) ||
        // ArduPilot automatically sets param4 to 1, so we have to allow for it.
        missionItem.param1() != 0 || missionItem.param2() != 0 || missionItem.param3() != 0 || (missionItem.param4() != 0 && missionItem.param4() != 1)) {
        return false;
    } else {
        return true;
    }
}

bool FixedWingLandingComplexItem::scanForItems(QmlObjectListModel* visualItems, bool flyView, PlanMasterController* masterController)
{
    return _scanForItems(visualItems, flyView, masterController, _isValidLandItem, _createItem);
}

// Never call this method directly. If you want to update the flight segments you emit _updateFlightPathSegmentsSignal()
void FixedWingLandingComplexItem::_updateFlightPathSegmentsDontCallDirectly(void)
{
    if (_cTerrainCollisionSegments != 0) {
        _cTerrainCollisionSegments = 0;
        emit terrainCollisionChanged(false);
    }

    _flightPathSegments.beginResetModel();
    _flightPathSegments.clearAndDeleteContents();
    if (useLoiterToAlt()->rawValue().toBool()) {
        _appendFlightPathSegment(FlightPathSegment::SegmentTypeGeneric, finalApproachCoordinate(), amslEntryAlt(), slopeStartCoordinate(),
                                 amslEntryAlt());  // Best we can do to simulate loiter circle terrain profile
        _appendFlightPathSegment(FlightPathSegment::SegmentTypeLand, slopeStartCoordinate(), amslEntryAlt(), landingCoordinate(), amslExitAlt());
    } else {
        _appendFlightPathSegment(FlightPathSegment::SegmentTypeLand, finalApproachCoordinate(), amslEntryAlt(), landingCoordinate(), amslExitAlt());
    }
    _flightPathSegments.endResetModel();

    if (_cTerrainCollisionSegments != 0) {
        emit terrainCollisionChanged(true);
    }

    _masterController->missionController()->recalcTerrainProfile();
}
