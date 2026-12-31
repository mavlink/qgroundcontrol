#include "CompInfoActuators.h"

#include <QtCore/QJsonDocument>

#include "ComponentMetadataSource.h"
#include "JsonParsing.h"
#include "JsonSchemaValidator.h"
#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(CompInfoActuatorsLog, "ComponentInformation.CompInfoActuators")

CompInfoActuators::CompInfoActuators(uint8_t compId_, ComponentMetadataSource* source_, QObject* parent)
    : CompInfo(COMP_METADATA_TYPE_ACTUATORS, compId_, source_, parent)
{}

void CompInfoActuators::setJson(const QString& metadataJsonFileName)
{
    if (!source || metadataJsonFileName.isEmpty()) {
        return;
    }

    QString errorString;
    QJsonDocument jsonDoc;
    if (!JsonParsing::isJsonFile(metadataJsonFileName, jsonDoc, errorString)) {
        qCWarning(CompInfoActuatorsLog) << "Metadata json file open failed: compid:" << compId << errorString;
        source->setActuatorsMetadata(compId, metadataJsonFileName, QJsonDocument());
        return;
    }

    QString schemaError;
    if (!JsonSchemaValidator::validate(jsonDoc, QStringLiteral(":/json/component_metadata/actuators.schema.json"), schemaError)) {
        qCWarning(CompInfoActuatorsLog) << "Metadata json schema validation failed: compid:" << compId << schemaError;
    }

    source->setActuatorsMetadata(compId, metadataJsonFileName, jsonDoc);
}
