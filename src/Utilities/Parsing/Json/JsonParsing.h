#pragma once

#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QJsonValue>
#include <QtCore/QList>
#include <QtCore/QStringList>
#include <QtCore/QVariantList>

#include "JsonValidation.h"

class QTranslator;
class QGeoCoordinate;

namespace JsonParsing {

constexpr const char *jsonVersionKey = "version";
constexpr const char *jsonFileTypeKey = "fileType";


/// Determines whether a file path contains parseable JSON content.
bool isJsonFile(const QString& fileName, QJsonDocument& jsonDoc, QString& errorString);

/// Determines whether an in-memory byte buffer contains parseable JSON content.
bool isJsonFile(const QByteArray& bytes, QJsonDocument& jsonDoc, QString& errorString);

/// Returns NaN if the value is null, or the value converted to double otherwise.
double possibleNaNJsonValue(const QJsonValue& value);

/// QGC plan coordinates use [latitude, longitude, altitude] ordering.
bool loadGeoCoordinate(const QJsonValue& jsonValue, bool altitudeRequired, QGeoCoordinate& coordinate,
                       QString& errorString);
void saveGeoCoordinate(const QGeoCoordinate& coordinate, bool writeAltitude, QJsonValue& jsonValue);
bool loadGeoCoordinateArray(const QJsonValue& jsonValue, bool altitudeRequired, QVariantList& points,
                            QString& errorString);
bool loadGeoCoordinateArray(const QJsonValue& jsonValue, bool altitudeRequired, QList<QGeoCoordinate>& points,
                            QString& errorString);
void saveGeoCoordinateArray(const QVariantList& points, bool writeAltitude, QJsonValue& jsonValue);
void saveGeoCoordinateArray(const QList<QGeoCoordinate>& points, bool writeAltitude, QJsonValue& jsonValue);

/// Translator used by `openInternalQGCJsonFile` for localized strings.
QTranslator *translator();

/// Saves the standard QGC file header (groundStation, fileType, version) into the json object.
void saveQGCJsonFileHeader(QJsonObject &jsonObject, const QString &fileType, int version);

/// Validates the standard parts of an external QGC json file (Plan file, ...).
/// Checks groundStation, fileType, and version keys.
bool validateExternalQGCJsonFile(const QJsonObject &jsonObject,
                                 const QString &expectedFileType,
                                 int minSupportedVersion,
                                 int maxSupportedVersion,
                                 int &version,
                                 QString &errorString);

/// Validates the standard parts of an internal QGC json file (FactMetaData, ...).
/// Checks fileType and version keys.
bool validateInternalQGCJsonFile(const QJsonObject &jsonObject,
                                 const QString &expectedFileType,
                                 int minSupportedVersion,
                                 int maxSupportedVersion,
                                 int &version,
                                 QString &errorString);

/// Opens, validates, and translates an internal QGC json file.
/// @param defaultTranslateKeys  Keys to translate when `translateKeys` is absent from the JSON.
/// @param defaultArrayIDKeys    Array ID keys to use when `_arrayIDKeys` is absent from the JSON.
QJsonObject openInternalQGCJsonFile(const QString &jsonFilename,
                                    const QString &expectedFileType,
                                    int minSupportedVersion,
                                    int maxSupportedVersion,
                                    int &version,
                                    QString &errorString,
                                    const QStringList &defaultTranslateKeys = {},
                                    const QStringList &defaultArrayIDKeys = {});

}  // namespace JsonParsing
