#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include "QmlObjectListModel.h"

// QGCObjectModels has no QML module, so its model is registered here.
struct QmlObjectListModelQmlType
{
    Q_GADGET
    QML_FOREIGN(QmlObjectListModel)
    QML_NAMED_ELEMENT(QmlObjectListModel)
    QML_UNCREATABLE("")
};
