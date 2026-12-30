#include "MapboxMapProvider.h"

#include "AppSettings.h"
#include "SettingsManager.h"

QList<Fact*> MapboxCustomMapProvider::sourceSettings() const
{
    AppSettings* const appSettings = SettingsManager::instance()->appSettings();
    return {appSettings->mapboxAccount(), appSettings->mapboxStyle()};
}

QString MapboxMapProvider::attribution() const
{
    // Mapbox asks for Maxar's credit as well on its satellite styles
    const bool satellite = (getMapStyle() == MapProvider::SatelliteMapDay) || (getMapStyle() == MapProvider::HybridMap);
    return satellite ? QStringLiteral("© Mapbox © OpenStreetMap © Maxar") : QStringLiteral("© Mapbox © OpenStreetMap");
}

Fact* MapboxMapProvider::tokenSetting() const
{
    return SettingsManager::instance()->appSettings()->mapboxToken();
}

bool MapboxMapProvider::isConfigured() const
{
    return !tokenSetting()->rawValue().toString().isEmpty();
}

bool MapboxCustomMapProvider::isConfigured() const
{
    AppSettings* const appSettings = SettingsManager::instance()->appSettings();
    return MapboxMapProvider::isConfigured() && !appSettings->mapboxAccount()->rawValue().toString().isEmpty() && !appSettings->mapboxStyle()->rawValue().toString().isEmpty();
}

QString MapboxMapProvider::_getURL(int x, int y, int zoom) const
{
    if (!isConfigured()) {
        return QString();
    }

    const QString mapBoxToken = tokenSetting()->rawValue().toString();
    if (_mapTypeId == QStringLiteral("mapbox.custom")) {
        static const QString MapBoxUrlCustom = QStringLiteral("https://api.mapbox.com/styles/v1/%1/%2/tiles/256/%3/%4/%5?access_token=%6");
        const QString mapBoxAccount = SettingsManager::instance()->appSettings()->mapboxAccount()->rawValue().toString();
        const QString mapBoxStyle = SettingsManager::instance()->appSettings()->mapboxStyle()->rawValue().toString();
        return MapBoxUrlCustom.arg(mapBoxAccount).arg(mapBoxStyle).arg(zoom).arg(x).arg(y).arg(mapBoxToken);
    }

    static const QString MapBoxUrl = QStringLiteral("https://api.mapbox.com/styles/v1/mapbox/%1/tiles/%2/%3/%4?access_token=%5");
    return MapBoxUrl.arg(_mapTypeId).arg(zoom).arg(x).arg(y).arg(mapBoxToken);
}
