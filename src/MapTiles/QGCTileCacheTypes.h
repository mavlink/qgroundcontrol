#pragma once

#include <functional>

#include <QtCore/QSet>
#include <QtCore/QString>
#include <QtCore/QStringList>

struct TileSetRecord
{
    quint64 setID = 0;
    QString name;
    QString mapTypeStr;
    double topleftLat = 0.;
    double topleftLon = 0.;
    double bottomRightLat = 0.;
    double bottomRightLon = 0.;
    int minZoom = 3;
    int maxZoom = 3;
    int type = -1;
    quint32 numTiles = 0;
    bool defaultSet = false;
    quint64 date = 0;
};

struct DeletedTileSet
{
    quint64 setID = 0;
    QString name;
};

struct TotalsResult
{
    quint32 totalCount = 0;
    quint64 totalSize = 0;
    quint32 defaultCount = 0;
    quint64 defaultSize = 0;
};

struct SetTotalsResult
{
    quint32 savedTileCount = 0;
    quint64 savedTileSize = 0;
    quint64 totalTileSize = 0;
    quint32 uniqueTileCount = 0;
    quint64 uniqueTileSize = 0;
};

struct DatabaseResult
{
    bool success = false;
    QString errorString;
    /// Cache IDs whose maps may have changed in a merge.
    QSet<int> importedTypes;
    /// Tiles from retired providers or incompatible data versions.
    quint64 tilesLeftOut = 0;
    /// Import only: names of the tile sets left out with those tiles, among them sets that held
    /// no tiles yet and would otherwise go unmentioned
    QStringList setsLeftOut;
};

using ProgressCallback = std::function<void(int)>;
