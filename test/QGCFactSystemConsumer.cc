#include <QtCore/QCoreApplication>

#include "FactGroup.h"
#include "MAVLinkParamType.h"
#include "SettingsFact.h"

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    FactGroup group(0);
    if (!group.factNames().isEmpty() || MAVLinkParamType::fromFactType(FactMetaData::valueTypeUint32) != MAV_PARAM_TYPE_UINT32) {
        return 1;
    }

    FactMetaData altitude(FactMetaData::valueTypeDouble, QStringLiteral("altitude"));
    altitude.setRawUnits(QStringLiteral("vertical m"));
    altitude.setRawDefaultValue(100.0);
    Fact fact(QStringLiteral("Flight"), &altitude);
    if (fact.cookedUnits() != QStringLiteral("m") || fact.cookedValue().toDouble() != 100.0) {
        return 2;
    }

    FactMetaData::setSettingsProvider({
        .adjustMetaData =
            [](const QString& groupName, FactMetaData& metadata, bool& visible) {
                if (groupName == QStringLiteral("Flight")) {
                    metadata.setRawDefaultValue(50.0);
                    visible = false;
                }
            },
    });
    SettingsFact setting(QStringLiteral("Flight"), &altitude);
    FactMetaData::setSettingsProvider({});
    return !setting.userVisible() && setting.rawValue().toDouble() == 50.0 ? 0 : 3;
}
