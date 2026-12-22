#include "ComponentInformationTranslation.h"

#include <QtCore/QDir>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QStandardPaths>
#include <QtCore/QXmlStreamReader>

#include "Compression.h"
#include "JsonParsing.h"
#include "JsonSchemaValidator.h"
#include "QGCCachedFileDownload.h"
#include "QGCLoggingCategory.h"
#include "QGCNetworkHelper.h"

QGC_LOGGING_CATEGORY(ComponentInformationTranslationLog, "ComponentInformation.ComponentInformationTranslation")

ComponentInformationTranslation::ComponentInformationTranslation(QObject* parent, QGCCachedFileDownload* cachedFileDownload)
    : QObject(parent)
    , _cachedFileDownload(cachedFileDownload)
{}

bool ComponentInformationTranslation::downloadAndTranslate(const QString& summaryJsonFile, const QString& toTranslateJsonFile, int maxCacheAgeSec, const QString& componentName)
{
    // Metadata is authored in English, no translation needed
    const QString locale = QLocale::system().name();
    if (locale.startsWith(QLatin1String("en"))) {
        qCDebug(ComponentInformationTranslationLog) << "Skipping translation for English locale" << locale << "for" << componentName;
        return false;
    }

    // Parse summary: find url for current locale
    _toTranslateJsonFile = toTranslateJsonFile;
    QString url = getUrlFromSummaryJson(summaryJsonFile, locale, componentName);
    if (url.isEmpty()) {
        return false;
    }

    // Download file
    connect(_cachedFileDownload, &QGCCachedFileDownload::finished, this, &ComponentInformationTranslation::onDownloadCompleted);
    if (!_cachedFileDownload->download(url, maxCacheAgeSec)) {
        qCWarning(ComponentInformationTranslationLog) << "Metadata translation download failed";
        disconnect(_cachedFileDownload, &QGCCachedFileDownload::finished, this, &ComponentInformationTranslation::onDownloadCompleted);
        return false;
    }
    return true;
}

QString ComponentInformationTranslation::getUrlFromSummaryJson(const QString& summaryJsonFile, const QString& locale, const QString& componentName)
{
    QString errorString;
    QJsonDocument jsonDoc;

    if (!JsonParsing::isJsonFile(summaryJsonFile, jsonDoc, errorString)) {
        qCWarning(ComponentInformationTranslationLog) << "Metadata translation summary json file open failed for" << componentName << ":" << errorString;
        return "";
    }
    QJsonObject jsonObj = jsonDoc.object();

    QJsonObject localeObj = jsonObj[locale].toObject();
    if (localeObj.isEmpty()) {
        qCWarning(ComponentInformationTranslationLog) << "Locale" << locale << "not found in translation json for" << componentName;
        return "";
    }

    QString url = localeObj["url"].toString();
    if (url.isEmpty()) {
        qCWarning(ComponentInformationTranslationLog) << "Locale" << locale << "has no url in translation json for" << componentName;
        return url;
    }

    // The summary comes from the vehicle, and QGCFileDownload reads anything that is not an HTTP URL as a local file
    if (!QGCNetworkHelper::isValidHttpUrl(url)) {
        qCWarning(ComponentInformationTranslationLog) << "Translation url for locale" << locale << "is not an HTTP URL for" << componentName << ":"
                                                      << QGCNetworkHelper::redactedUrlForLogging(url);
        return "";
    }
    return url;
}

void ComponentInformationTranslation::onDownloadCompleted(bool success, const QString& localFile, QString errorMsg, [[maybe_unused]] bool fromCache)
{
    disconnect(_cachedFileDownload, &QGCCachedFileDownload::finished, this, &ComponentInformationTranslation::onDownloadCompleted);

    QString tsFileName = localFile;
    bool deleteFile = false;
    if (success && Compression::isCompressedFile(localFile)) {
        tsFileName = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation)).absoluteFilePath("qgc_translation_file_decompressed.ts");
        if (const Compression::Outcome outcome = Compression::decompressFileToFile(localFile, tsFileName, nullptr, Compression::kMaxMetadataBytes); outcome) {
            deleteFile = true;  // Mark for cleanup since we decompressed
        } else {
            const QString remoteFile = _cachedFileDownload->url().toString();
            errorMsg = "Decompression of translation file failed: " + remoteFile + ": " + outcome.description();
        }
    }

    // Translate json file to new temp file
    QString translatedJsonFilename;
    if (errorMsg.isEmpty()) {
        translatedJsonFilename = translateJsonUsingTS(_toTranslateJsonFile, tsFileName);
        if (translatedJsonFilename.isEmpty()) {
            errorMsg = "Failed to translate json file";
        }
    }

    if (deleteFile) {
        QFile(localFile).remove();
    }

    emit downloadComplete(translatedJsonFilename, errorMsg);
}

QString ComponentInformationTranslation::translateJsonUsingTS(const QString& toTranslateJsonFile, const QString& tsFile)
{
    qCDebug(ComponentInformationTranslationLog) << "Translating" << toTranslateJsonFile << "using" << tsFile;

    // Open JSON and get the 'translation' object
    QString errorString;
    QJsonDocument jsonDoc;

    if (!JsonParsing::isJsonFile(toTranslateJsonFile, jsonDoc, errorString)) {
        qCWarning(ComponentInformationTranslationLog) << "Metadata json file to translate open failed:" << errorString;
        return "";
    }

    QString schemaError;
    if (!JsonSchemaValidator::validate(jsonDoc, QStringLiteral(":/json/component_metadata/translation.schema.json"), schemaError)) {
        qCWarning(ComponentInformationTranslationLog) << "Translation json schema validation failed:" << schemaError;
    }

    QJsonObject jsonObj = jsonDoc.object();

    QJsonObject translationObj = jsonObj["translation"].toObject();
    if (translationObj.isEmpty()) {
        qCWarning(ComponentInformationTranslationLog) << "json file does not contain 'translation' object";
        return "";
    }

    // Open and parse TS file into a hash table
    QHash<QString, QString> translations;
    QFile xmlFile(tsFile);
    if (!xmlFile.open(QIODevice::ReadOnly)) {
        qCWarning(ComponentInformationTranslationLog) << "Failed opening TS file";
        return "";
    }

    QXmlStreamReader xml(xmlFile.readAll());
    xmlFile.close();
    if (xml.hasError()) {
        qCWarning(ComponentInformationTranslationLog) << "Badly formed TS (XML)" << xml.errorString();
        return "";
    }

    bool insideTS = false;

    while (!xml.atEnd()) {
        if (xml.isStartElement()) {
            QString elementName = xml.name().toString();

            if (elementName == "TS") {
                insideTS = true;
            } else if (insideTS && elementName == "context") {
                // Read whole <context>
                QString name;
                QString translation;
                bool insideMessage = false;
                while (!xml.atEnd()) {
                    if (xml.isStartElement()) {
                        if (xml.name().toString() == "message") {
                            insideMessage = true;
                        } else if (xml.name().toString() == "name" && !insideMessage) {
                            name = xml.readElementText();
                        } else if (xml.name().toString() == "translation" && insideMessage) {
                            translation = xml.readElementText();
                        }
                    } else if (xml.isEndElement()) {
                        if (xml.name().toString() == "context") {
                            break;
                        } else if (xml.name().toString() == "message") {
                            insideMessage = false;
                        }
                    }

                    xml.readNext();
                }

                if (name != "" && translation != "") {
                    translations[name] = translation;
                }
            }

        } else if (xml.isEndElement()) {
            QString elementName = xml.name().toString();

            if (elementName == "TS") {
                insideTS = false;
            }
        }
        xml.readNext();
    }

    if (translations.isEmpty()) {
        qCWarning(ComponentInformationTranslationLog) << "No translations found in TS file";
        return "";
    }

    // Translate the json document
    jsonDoc.setObject(translate(translationObj, translations, jsonDoc.object()));

    // Write to file
    QString translatedFileName = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation)).absoluteFilePath("qgc_translated_metadata.json");

    QFile translatedFile(translatedFileName);
    if (!translatedFile.open(QFile::WriteOnly | QFile::Truncate)) {
        errorString = tr("File open failed: file:error %1 %2").arg(translatedFile.fileName()).arg(translatedFile.errorString());
        return "";
    }
    translatedFile.write(jsonDoc.toJson());
    translatedFile.close();

    qCDebug(ComponentInformationTranslationLog) << "JSON file" << toTranslateJsonFile << "successfully translated to" << translatedFileName;
    return translatedFileName;
}

QJsonObject ComponentInformationTranslation::translate(const QJsonObject& translationObj, const QHash<QString, QString>& translations, QJsonObject doc)
{
    QJsonObject defs = translationObj["$defs"].toObject();
    if (translationObj.contains("items")) {
        doc = translateItems("", defs, translationObj["items"].toObject(), translations, doc);
    }
    if (translationObj.contains("$ref")) {
        doc = translateItems("", defs, defs[getRefName(translationObj["$ref"].toString())].toObject(), translations, doc);
    }
    return doc;
}

QJsonObject ComponentInformationTranslation::translateItems(const QString& prefix, const QJsonObject& defs, const QJsonObject& translationObj,
                                                            const QHash<QString, QString>& translations, QJsonObject jsonData)
{
    for (auto translationItemIter = translationObj.begin(); translationItemIter != translationObj.end(); ++translationItemIter) {
        QStringList translationKeys;
        if (translationItemIter.key() == "*") {
            translationKeys = jsonData.keys();
        } else {
            translationKeys.append(translationItemIter.key());
        }
        for (const auto& jsonItem : translationKeys) {
            QString nextPrefix = prefix + '/' + jsonItem;
            QJsonObject nextTranslationObj = translationItemIter.value().toObject();
            if (jsonData.contains(jsonItem)) {
                jsonData[jsonItem] = translateTranslationItems(nextPrefix, defs, nextTranslationObj, translations, jsonData[jsonItem]);
            }
        }
    }
    return jsonData;
}

QString ComponentInformationTranslation::getRefName(const QString& ref)
{
    // expected format: '#/$defs/<name>'
    return ref.mid(8);
}

QJsonValue ComponentInformationTranslation::translateTranslationItems(const QString& prefix, const QJsonObject& defs, const QJsonObject& translationObj,
                                                                      const QHash<QString, QString>& translations, QJsonValue jsonData)
{
    if (translationObj.contains("list")) {
        QJsonObject translationList = translationObj["list"].toObject();
        QString key = translationList["key"].toString();
        int idx = 0;
        QJsonArray array = jsonData.toArray();
        for (const auto& listEntry : array) {
            QString value;
            if (!key.isEmpty() && listEntry.toObject().contains(key)) {
                value = listEntry.toObject()[key].toString();
            } else {
                value = QString::number(idx);
            }
            array[idx] = translateTranslationItems(prefix + '/' + value, defs, translationList, translations, listEntry);
            ++idx;
        }
        jsonData = array;
    }
    if (translationObj.contains("translate")) {
        for (const auto& translateName : translationObj["translate"].toArray()) {
            QString translateNameStr = translateName.toString();
            if (jsonData.toObject().contains(translateNameStr)) {
                if (jsonData[translateNameStr].isString()) {
                    auto lookupIter = translations.find(prefix + '/' + translateNameStr);
                    if (lookupIter != translations.end()) {
                        // We need to copy as there's no way to modify nested elements! See https://bugreports.qt.io/browse/QTBUG-25723
                        QJsonObject obj = jsonData.toObject();
                        obj.insert(translateNameStr, lookupIter.value());
                        jsonData = obj;
                    }
                } else if (jsonData[translateNameStr].isArray()) {  // List of strings
                    QJsonArray jsonArray = jsonData[translateNameStr].toArray();
                    for (int i = 0; i < jsonArray.count(); ++i) {
                        auto lookupIter = translations.find(prefix + '/' + translateNameStr + '/' + QString::number(i));
                        if (lookupIter != translations.end()) {
                            jsonArray.replace(i, lookupIter.value());
                        }
                    }
                    QJsonObject obj = jsonData.toObject();
                    obj[translateNameStr] = jsonArray;
                    jsonData = obj;
                }
            }
        }
    }

    if (translationObj.contains("translate-global")) {
        for (const auto& translateName : translationObj["translate-global"].toArray()) {
            QString translateNameStr = translateName.toString();
            if (jsonData.toObject().contains(translateNameStr)) {
                if (jsonData[translateNameStr].isString()) {
                    auto lookupIter = translations.find("$globals/" + translateNameStr + "/" + jsonData[translateNameStr].toString());
                    if (lookupIter != translations.end()) {
                        QJsonObject obj = jsonData.toObject();
                        obj.insert(translateNameStr, lookupIter.value());
                        jsonData = obj;
                    }
                } else if (jsonData[translateNameStr].isArray()) {  // List of strings
                    QJsonArray jsonArray = jsonData[translateNameStr].toArray();
                    for (int i = 0; i < jsonArray.count(); ++i) {
                        auto lookupIter = translations.find("$globals/" + translateNameStr + '/' + jsonArray[i].toString());
                        if (lookupIter != translations.end()) {
                            jsonArray.replace(i, lookupIter.value());
                        }
                    }
                    QJsonObject obj = jsonData.toObject();
                    obj[translateNameStr] = jsonArray;
                    jsonData = obj;
                }
            }
        }
    }
    if (translationObj.contains("items")) {
        jsonData = translateItems(prefix, defs, translationObj["items"].toObject(), translations, jsonData.toObject());
    }
    if (translationObj.contains("$ref")) {
        jsonData = translateTranslationItems(prefix, defs, defs[getRefName(translationObj["$ref"].toString())].toObject(), translations, jsonData);
    }
    return jsonData;
}
