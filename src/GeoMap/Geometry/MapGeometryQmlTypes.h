#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include "QGCMapCircle.h"

struct QGCMapCircleQmlType
{
    Q_GADGET
    QML_FOREIGN(QGCMapCircle)
    QML_NAMED_ELEMENT(QGCMapCircle)
};
