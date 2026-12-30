#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include "Fact.h"
#include "FactGroup.h"
#include "FactMetaData.h"
#include "SettingsFact.h"

struct FactQmlType
{
    Q_GADGET
    QML_FOREIGN(Fact)
    QML_NAMED_ELEMENT(Fact)
};

struct FactMetaDataQmlType
{
    Q_GADGET
    QML_FOREIGN(FactMetaData)
    QML_NAMED_ELEMENT(FactMetaData)
};

struct FactGroupQmlType
{
    Q_GADGET
    QML_FOREIGN(FactGroup)
    QML_NAMED_ELEMENT(FactGroup)
    QML_UNCREATABLE("")
};

struct SettingsFactQmlType
{
    Q_GADGET
    QML_FOREIGN(SettingsFact)
    QML_NAMED_ELEMENT(SettingsFact)
    QML_UNCREATABLE("")
};
