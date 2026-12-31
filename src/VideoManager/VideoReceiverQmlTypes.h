#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include "VideoReceiver.h"
#include "VideoStreamStats.h"

// The receiver library has no QML module. Keep its types in the application's QGC module.
struct VideoReceiverQmlType
{
    Q_GADGET
    QML_FOREIGN(VideoReceiver)
    QML_NAMED_ELEMENT(VideoReceiver)
    QML_UNCREATABLE("")
};

struct VideoStreamStatsQmlType
{
    Q_GADGET
    QML_FOREIGN(VideoStreamStats)
    QML_VALUE_TYPE(videoStreamStats)
};
