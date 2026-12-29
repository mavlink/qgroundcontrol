#pragma once

#include <QtCore/QObject>

#include "MapProvider.h"

static constexpr const quint32 AVERAGE_TIANDITU_STREET_MAP = 1297;
static constexpr const quint32 AVERAGE_TIANDITU_SAT_MAP = 19597;

class TianDiTuProvider : public MapProvider
{
protected:
    TianDiTuProvider(const QString& mapName, const QString& mapTypeCode, const QString& imageFormat, quint32 averageSize, MapProvider::MapStyle mapType)
        : MapProvider(mapName, QStringLiteral("https://map.tianditu.gov.cn/"), imageFormat, averageSize, mapType)
        , _mapType(mapTypeCode)
    {}

public:
    /// img_w / vec_w stop at level 18; beyond it the server replies 200 with one and the
    /// same placeholder image, which would drape as a blank tile
    int maximumZoom() const final { return 18; }
    QString attribution() const final { return QStringLiteral("© Tianditu"); }
    Fact* tokenSetting() const final;
    bool isConfigured() const final;

    /// The server answers 403 to requests carrying a browser User-Agent, which is what
    /// QGC sends to every other provider, so identify as the application here.
    const char* userAgent() const final { return "QGroundControl"; }

private:
    QString _getURL(int x, int y, int zoom) const final;

    const QString _mapType;
    const QString _mapUrl = QStringLiteral("https://t%1.tianditu.gov.cn/DataServer?tk=%2&T=%3&x=%4&y=%5&l=%6");
};

class TianDiTuRoadProvider : public TianDiTuProvider
{
public:
    TianDiTuRoadProvider()
        : TianDiTuProvider(QObject::tr("TianDiTu Road"), QStringLiteral("vec_w"), QStringLiteral("png"), AVERAGE_TIANDITU_STREET_MAP, MapProvider::StreetMap)
    {}
};

class TianDiTuSatelliteProvider : public TianDiTuProvider
{
public:
    TianDiTuSatelliteProvider()
        : TianDiTuProvider(QObject::tr("TianDiTu Satellite"), QStringLiteral("img_w"), QStringLiteral("jpg"), AVERAGE_TIANDITU_SAT_MAP, MapProvider::SatelliteMapDay)
    {}
};
