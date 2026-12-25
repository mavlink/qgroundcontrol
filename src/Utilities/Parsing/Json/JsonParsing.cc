#include "JsonParsing.h"

#include <limits>

#include <QtCore/QApplicationStatic>
#include <QtCore/QCache>
#include <QtCore/QCoreApplication>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonParseError>
#include <QtCore/QMutex>
#include <QtCore/QObject>
#include <QtCore/QTranslator>
#include <QtPositioning/QGeoCoordinate>

#include "Compression.h"
#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(JsonParsingLog, "Utilities.Parsing.Json")

namespace {

constexpr qsizetype kBuiltInFilesMaxBytes = 8 * 1024 * 1024;

struct BuiltInFiles
{
    QMutex mutex;
    QCache<QString, QJsonDocument> documents{kBuiltInFilesMaxBytes};
};
Q_GLOBAL_STATIC(BuiltInFiles, s_builtInFiles)

/// Far more than any JSON file QGC reads, and small enough to hold in memory
constexpr qint64 kMaxJsonBytes = 256LL * 1024 * 1024;

bool parseJson(const Compression::Outcome& read, const QByteArray& json, QJsonDocument& jsonDoc, QString& errorString)
{
    jsonDoc = {};
    if (!read) {
        errorString = read.description();
        return false;
    }

    QJsonParseError parseError;
    jsonDoc = QJsonDocument::fromJson(json, &parseError);
    if (parseError.error == QJsonParseError::NoError) {
        return true;
    }

    qCDebug(JsonParsingLog) << "Json read error" << json.mid(qMax(0, parseError.offset - 100), 200).constData();
    errorString = QStringLiteral("%1 (offset %2)").arg(parseError.errorString()).arg(parseError.offset);
    return false;
}

}  // namespace

namespace JsonParsing {

bool isJsonFile(const QByteArray& bytes, QJsonDocument& jsonDoc, QString& errorString)
{
    QByteArray json;
    const Compression::Outcome read = Compression::decompressDataToMemory(bytes, json, kMaxJsonBytes);
    return parseJson(read, json, jsonDoc, errorString);
}

bool isJsonFile(const QString& fileName, QJsonDocument& jsonDoc, QString& errorString)
{
    // The app's own files don't change while it runs, and each vehicle reads the same ones
    const bool builtIn = fileName.startsWith(QLatin1String(":/"));
    if (builtIn) {
        const QMutexLocker locker(&s_builtInFiles->mutex);
        if (const QJsonDocument* const cached = s_builtInFiles->documents.object(fileName)) {
            jsonDoc = *cached;
            return true;
        }
    }

    QByteArray json;
    const Compression::Outcome read = Compression::decompressFileToMemory(fileName, json, kMaxJsonBytes);
    if (!parseJson(read, json, jsonDoc, errorString)) {
        return false;
    }
    if (builtIn) {
        const QMutexLocker locker(&s_builtInFiles->mutex);
        (void) s_builtInFiles->documents.insert(fileName, new QJsonDocument(jsonDoc), json.size());
    }
    return true;
}

double possibleNaNJsonValue(const QJsonValue& value)
{
    if (value.type() == QJsonValue::Null) {
        return std::numeric_limits<double>::quiet_NaN();
    }

    return value.toDouble();
}

bool loadGeoCoordinate(const QJsonValue& jsonValue, bool altitudeRequired, QGeoCoordinate& coordinate, QString& errorString)
{
    // Keep the existing translation context for plan coordinate errors.
    if (!jsonValue.isArray()) {
        errorString = QCoreApplication::translate("GeoJsonHelper", "value for coordinate is not array");
        return false;
    }

    const QJsonArray coordinateArray = jsonValue.toArray();
    const int requiredCount = altitudeRequired ? 3 : 2;
    if (coordinateArray.count() != requiredCount) {
        errorString = QCoreApplication::translate("GeoJsonHelper", "Coordinate array must contain %1 values").arg(requiredCount);
        return false;
    }

    for (const QJsonValue& coordinateValue : coordinateArray) {
        if ((coordinateValue.type() != QJsonValue::Double) && (coordinateValue.type() != QJsonValue::Null)) {
            errorString =
                QCoreApplication::translate("GeoJsonHelper", "Coordinate array may only contain double values, found: %1").arg(jsonValueTypeToString(coordinateValue.type()));
            return false;
        }
    }

    coordinate = QGeoCoordinate(possibleNaNJsonValue(coordinateArray[0]), possibleNaNJsonValue(coordinateArray[1]));

    if (altitudeRequired) {
        coordinate.setAltitude(possibleNaNJsonValue(coordinateArray[2]));
    }

    return true;
}

void saveGeoCoordinate(const QGeoCoordinate& coordinate, bool writeAltitude, QJsonValue& jsonValue)
{
    QJsonArray coordinateArray;
    coordinateArray << coordinate.latitude() << coordinate.longitude();

    if (writeAltitude) {
        coordinateArray << coordinate.altitude();
    }

    jsonValue = QJsonValue(coordinateArray);
}

bool loadGeoCoordinateArray(const QJsonValue& jsonValue, bool altitudeRequired, QVariantList& rgVarPoints, QString& errorString)
{
    if (!jsonValue.isArray()) {
        errorString = QCoreApplication::translate("GeoJsonHelper", "value for coordinate array is not array");
        return false;
    }

    const QJsonArray rgJsonPoints = jsonValue.toArray();

    rgVarPoints.clear();
    for (const QJsonValue& point : rgJsonPoints) {
        QGeoCoordinate coordinate;
        if (!loadGeoCoordinate(point, altitudeRequired, coordinate, errorString)) {
            return false;
        }
        rgVarPoints.append(QVariant::fromValue(coordinate));
    }

    return true;
}

bool loadGeoCoordinateArray(const QJsonValue& jsonValue, bool altitudeRequired, QList<QGeoCoordinate>& rgPoints, QString& errorString)
{
    QVariantList rgVarPoints;

    if (!loadGeoCoordinateArray(jsonValue, altitudeRequired, rgVarPoints, errorString)) {
        return false;
    }

    rgPoints.clear();
    for (const QVariant& point : rgVarPoints) {
        rgPoints.append(point.value<QGeoCoordinate>());
    }

    return true;
}

void saveGeoCoordinateArray(const QVariantList& rgVarPoints, bool writeAltitude, QJsonValue& jsonValue)
{
    QJsonArray rgJsonPoints;
    for (const QVariant& point : rgVarPoints) {
        QJsonValue jsonPoint;
        saveGeoCoordinate(point.value<QGeoCoordinate>(), writeAltitude, jsonPoint);
        rgJsonPoints.append(jsonPoint);
    }

    jsonValue = rgJsonPoints;
}

void saveGeoCoordinateArray(const QList<QGeoCoordinate>& rgPoints, bool writeAltitude, QJsonValue& jsonValue)
{
    QVariantList rgVarPoints;
    for (const QGeoCoordinate& coord : rgPoints) {
        rgVarPoints.append(QVariant::fromValue(coord));
    }

    saveGeoCoordinateArray(rgVarPoints, writeAltitude, jsonValue);
}

}  // namespace JsonParsing

// ---------------------------------------------------------------------------
// QGC json file header / translation utilities
// ---------------------------------------------------------------------------

namespace {

constexpr const char* _translateKeysKey = "translateKeys";
constexpr const char* _arrayIDKeysKey = "_arrayIDKeys";
constexpr const char* _jsonGroundStationKey = "groundStation";
constexpr const char* _jsonGroundStationValue = "QGroundControl";

Q_APPLICATION_STATIC(QTranslator, s_jsonTranslator);

QJsonObject translateObject(QJsonObject& jsonObject, const QString& translateContext, const QStringList& translateKeys);

QJsonArray translateArray(QJsonArray& jsonArray, const QString& translateContext, const QStringList& translateKeys)
{
    for (qsizetype i = 0; i < jsonArray.count(); i++) {
        QJsonObject childJsonObject = jsonArray[i].toObject();
        jsonArray[i] = translateObject(childJsonObject, translateContext, translateKeys);
    }
    return jsonArray;
}

QJsonObject translateObject(QJsonObject& jsonObject, const QString& translateContext, const QStringList& translateKeys)
{
    for (const QString& key : jsonObject.keys()) {
        if (jsonObject[key].isString()) {
            QString locString = jsonObject[key].toString();
            if (!translateKeys.contains(key)) {
                continue;
            }

            QString disambiguation;
            const QString disambiguationPrefix("#loc.disambiguation#");
            if (locString.startsWith(disambiguationPrefix)) {
                locString = locString.right(locString.length() - disambiguationPrefix.length());
                const int commentEndIndex = locString.indexOf("#");
                if (commentEndIndex != -1) {
                    disambiguation = locString.left(commentEndIndex);
                    locString = locString.right(locString.length() - disambiguation.length() - 1);
                }
            }

            const QString xlatString =
                JsonParsing::translator()->translate(translateContext.toUtf8().constData(), locString.toUtf8().constData(), disambiguation.toUtf8().constData());
            if (!xlatString.isNull()) {
                jsonObject[key] = xlatString;
            }
        } else if (jsonObject[key].isArray()) {
            QJsonArray childJsonArray = jsonObject[key].toArray();
            jsonObject[key] = translateArray(childJsonArray, translateContext, translateKeys);
        } else if (jsonObject[key].isObject()) {
            QJsonObject childJsonObject = jsonObject[key].toObject();
            jsonObject[key] = translateObject(childJsonObject, translateContext, translateKeys);
        }
    }
    return jsonObject;
}

/// Resolves the translate-keys list for `jsonObject`. If the JSON omits `translateKeys`
/// and the caller supplied non-empty defaults, those defaults are written in.
/// Same logic for `_arrayIDKeys` and `defaultArrayIDKeys`.
QStringList resolveTranslateKeys(QJsonObject& jsonObject, const QStringList& defaultTranslateKeys, const QStringList& defaultArrayIDKeys)
{
    QString translateKeys;
    if (jsonObject.contains(_translateKeysKey)) {
        translateKeys = jsonObject[_translateKeysKey].toString();
    } else if (!defaultTranslateKeys.isEmpty()) {
        translateKeys = defaultTranslateKeys.join(",");
        jsonObject[_translateKeysKey] = translateKeys;
    }

    if (!jsonObject.contains(_arrayIDKeysKey) && !defaultArrayIDKeys.isEmpty()) {
        jsonObject[_arrayIDKeysKey] = defaultArrayIDKeys.join(",");
    }

    if (translateKeys.isEmpty()) {
        return {};
    }
    return translateKeys.split(",");
}

}  // namespace

namespace JsonParsing {

QTranslator* translator()
{
    return s_jsonTranslator();
}

void saveQGCJsonFileHeader(QJsonObject& jsonObject, const QString& fileType, int version)
{
    jsonObject[_jsonGroundStationKey] = _jsonGroundStationValue;
    jsonObject[jsonFileTypeKey] = fileType;
    jsonObject[jsonVersionKey] = version;
}

bool validateInternalQGCJsonFile(const QJsonObject& jsonObject, const QString& expectedFileType, int minSupportedVersion, int maxSupportedVersion, int& version,
                                 QString& errorString)
{
    static const QList<KeyValidateInfo> requiredKeys = {
        {jsonFileTypeKey, QJsonValue::String, true},
        {jsonVersionKey, QJsonValue::Double, true},
    };

    if (!validateKeys(jsonObject, requiredKeys, errorString)) {
        return false;
    }

    const QString fileTypeValue = jsonObject[jsonFileTypeKey].toString();
    if (fileTypeValue != expectedFileType) {
        errorString = QObject::tr("Incorrect file type key expected:%1 actual:%2").arg(expectedFileType, fileTypeValue);
        return false;
    }

    version = jsonObject[jsonVersionKey].toInt();
    if (version < minSupportedVersion) {
        errorString = QObject::tr("File version %1 is no longer supported").arg(version);
        return false;
    }

    if (version > maxSupportedVersion) {
        errorString = QObject::tr("File version %1 is newer than current supported version %2").arg(version).arg(maxSupportedVersion);
        return false;
    }

    return true;
}

bool validateExternalQGCJsonFile(const QJsonObject& jsonObject, const QString& expectedFileType, int minSupportedVersion, int maxSupportedVersion, int& version,
                                 QString& errorString)
{
    static const QList<KeyValidateInfo> requiredKeys = {
        {_jsonGroundStationKey, QJsonValue::String, true},
    };

    if (!validateKeys(jsonObject, requiredKeys, errorString)) {
        return false;
    }

    return validateInternalQGCJsonFile(jsonObject, expectedFileType, minSupportedVersion, maxSupportedVersion, version, errorString);
}

QJsonObject openInternalQGCJsonFile(const QString& jsonFilename, const QString& expectedFileType, int minSupportedVersion, int maxSupportedVersion, int& version,
                                    QString& errorString, const QStringList& defaultTranslateKeys, const QStringList& defaultArrayIDKeys)
{
    QJsonDocument doc;
    if (!isJsonFile(jsonFilename, doc, errorString)) {
        errorString = QObject::tr("Unable to parse json file: %1 error: %2").arg(jsonFilename, errorString);
        return {};
    }

    if (!doc.isObject()) {
        errorString = QObject::tr("Root of json file is not object: %1").arg(jsonFilename);
        return {};
    }

    QJsonObject jsonObject = doc.object();
    const bool success = validateInternalQGCJsonFile(jsonObject, expectedFileType, minSupportedVersion, maxSupportedVersion, version, errorString);
    if (!success) {
        errorString = QObject::tr("Json file: '%1'. %2").arg(jsonFilename, errorString);
        return {};
    }

    const QStringList translateKeys = resolveTranslateKeys(jsonObject, defaultTranslateKeys, defaultArrayIDKeys);
    const QString context = QFileInfo(jsonFilename).fileName();
    return translateObject(jsonObject, context, translateKeys);
}

}  // namespace JsonParsing
