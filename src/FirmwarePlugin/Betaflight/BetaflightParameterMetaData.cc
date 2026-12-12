#include "BetaflightParameterMetaData.h"

#include <QtCore/QJsonArray>

#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(BetaflightParameterMetaDataLog, "FirmwarePlugin.BetaflightParameterMetaData")

BetaflightParameterMetaData::BetaflightParameterMetaData(QObject* parent)
    : ParameterMetaData(parent)
{}

void BetaflightParameterMetaData::parseParameterJson(const QJsonObject& json)
{
    const QJsonArray parameters = json.value(u"parameters").toArray();
    for (const auto& paramVal : parameters) {
        const QJsonObject param = paramVal.toObject();
        const QString name = param.value(u"name").toString();
        if (name.isEmpty()) {
            continue;
        }
        _paramJsonByName.insert(name, param);
    }
}

FactMetaData* BetaflightParameterMetaData::_lookupMetaData(const QString& name, FactMetaData::ValueType_t /*type*/)
{
    const QJsonObject param = _paramJsonByName.take(name);
    if (param.isEmpty()) {
        return nullptr;
    }

    FactMetaData* metaData = FactMetaData::createFromJsonObject(param, kEmptyDefines, this);
    if (metaData->name().isEmpty()) {
        qCWarning(BetaflightParameterMetaDataLog) << "Skipping invalid parameter metadata:" << name;
        delete metaData;
        return nullptr;
    }
    return metaData;
}
