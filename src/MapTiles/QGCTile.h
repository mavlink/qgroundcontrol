#pragma once

#include <QtCore/QList>
#include <QtCore/QMetaType>
#include <QtCore/QString>

struct QGCTile
{
    enum TileState
    {
        StatePending = 0,
        StateDownloading,
        StateError,
        StateMissing = 4  ///< the server has no such tile. Saved in the cache, so the value stays
    };

    int x = 0;
    int y = 0;
    int z = 0;
    quint64 tileSet = UINT64_MAX;
    QString hash;
    int type = -1;
};
Q_DECLARE_METATYPE(QGCTile)
Q_DECLARE_METATYPE(QGCTile*)
Q_DECLARE_METATYPE(QList<QGCTile*>)
