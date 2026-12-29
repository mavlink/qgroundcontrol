#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QMetaType>
#include <QtCore/QString>

struct QGCCacheTile
{
    QGCCacheTile(const QString& hash_, const QByteArray& img_, const QString& format_, const QString& type_, quint64 tileSet_ = UINT64_MAX)
        : tileSet(tileSet_)
        , hash(hash_)
        , img(img_)
        , format(format_)
        , type(type_)
    {}
    /// The server confirmed this tile was missing when the offline set was downloaded.
    QGCCacheTile(const QString& hash_, quint64 tileSet_)
        : tileSet(tileSet_)
        , hash(hash_)
        , missing(true)
    {}

    quint64 tileSet;
    QString hash;
    QByteArray img;
    QString format;
    QString type;
    bool missing = false;
};
Q_DECLARE_METATYPE(QGCCacheTile)
Q_DECLARE_METATYPE(QGCCacheTile*)
