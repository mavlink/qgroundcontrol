#include "EsriMapProvider.h"

#include "AppSettings.h"
#include "SettingsManager.h"

Fact* EsriMapProvider::tokenSetting() const
{
    return SettingsManager::instance()->appSettings()->esriToken();
}

QByteArray EsriMapProvider::getToken() const
{
    return tokenSetting()->rawValue().toString().toUtf8();
}

QUrl EsriMapProvider::supplierListUrl() const
{
    return QUrl(QStringLiteral("https://static.arcgis.com/attribution/%1").arg(_mapTypeId));
}

QString EsriMapProvider::attributionOf(const QStringList& suppliers) const
{
    return QStringLiteral("Powered by Esri | ") + suppliers.join(QStringLiteral(", "));
}

bool EsriMapProvider::isNoTileImage(QByteArrayView image) const
{
    // "Map data not yet available"
    return _isImage(image, 2521, "9eafd300d61393184a4abc1d458564cfd1cd9b6f9c4e9c74687045c0a0e5b858");
}

QString EsriMapProvider::_getURL(int x, int y, int zoom) const
{
    return _mapUrl.arg(_mapTypeId).arg(zoom).arg(y).arg(x);
}
