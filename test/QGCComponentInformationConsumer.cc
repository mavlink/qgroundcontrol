#include <QtCore/QCoreApplication>
#include <QtCore/QStandardPaths>
#include <QtCore/QTemporaryFile>

#include "CompInfoParam.h"
#include "ComponentInformationManager.h"

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    QStandardPaths::setTestModeEnabled(true);
    ComponentInformationManager manager(nullptr);
    QObject::connect(&manager, &ComponentInformationManager::requestAllComplete, &app, &QCoreApplication::quit);
    manager.requestAllComponentInformation(nullptr, nullptr);
    if (app.exec() != 0 || !QFile::exists(QStringLiteral(":/json/component_metadata/parameter.schema.json"))) {
        return 1;
    }

    QTemporaryFile metadata;
    const QByteArray json = R"({"version":1,"parameters":[{"name":"GAIN_{n}","type":"Float","shortDesc":"Gain for motor {n}"}]})";
    if (!metadata.open() || metadata.write(json) != json.size()) {
        return 2;
    }
    metadata.close();
    CompInfoParam* const parameters = manager.compInfoParam(MAV_COMP_ID_AUTOPILOT1);
    parameters->setJson(metadata.fileName());
    const auto* const fact = parameters->factMetaDataForName(QStringLiteral("GAIN_3"), FactMetaData::valueTypeFloat);
    return fact && fact->shortDescription() == QStringLiteral("Gain for motor 3") ? 0 : 3;
}
