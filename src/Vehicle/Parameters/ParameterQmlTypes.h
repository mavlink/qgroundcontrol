#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include "ParameterManager.h"

struct ParameterManagerQmlType
{
    Q_GADGET
    QML_FOREIGN(ParameterManager)
    QML_NAMED_ELEMENT(ParameterManager)
    QML_UNCREATABLE("")
};
