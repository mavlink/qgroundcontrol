#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include "QGCOptions.h"
#include "QGCPalette.h"

struct QGCFlyViewOptionsQmlType
{
    Q_GADGET
    QML_FOREIGN(QGCFlyViewOptions)
    QML_NAMED_ELEMENT(QGCFlyViewOptions)
    QML_UNCREATABLE("")
};

struct QGCOptionsQmlType
{
    Q_GADGET
    QML_FOREIGN(QGCOptions)
    QML_NAMED_ELEMENT(QGCOptions)
    QML_UNCREATABLE("")
};

struct QGCPaletteQmlType
{
    Q_GADGET
    QML_FOREIGN(QGCPalette)
    QML_NAMED_ELEMENT(QGCPalette)
};
