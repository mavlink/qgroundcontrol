#include "GenericMapProvider.h"

#include "AppSettings.h"
#include "SettingsManager.h"

QList<Fact*> CustomURLMapProvider::sourceSettings() const
{
    return {SettingsManager::instance()->appSettings()->customURL()};
}

bool CustomURLMapProvider::isConfigured() const
{
    return !SettingsManager::instance()->appSettings()->customURL()->rawValue().toString().isEmpty();
}

QString CustomURLMapProvider::_getURL(int x, int y, int zoom) const
{
    QString url = SettingsManager::instance()->appSettings()->customURL()->rawValue().toString();
    (void) url.replace("{x}", QString::number(x));
    (void) url.replace("{y}", QString::number(y));
    static const QRegularExpression zoomRegExp("\\{(z|zoom)\\}");
    (void) url.replace(zoomRegExp, QString::number(zoom));
    return url;
}

QString CyberJapanMapProvider::_getURL(int x, int y, int zoom) const
{
    return _mapUrl.arg(_mapTypeId).arg(zoom).arg(x).arg(y).arg(_imageFormat);
}

QString LINZBasemapMapProvider::_getURL(int x, int y, int zoom) const
{
    return _mapUrl.arg(zoom).arg(x).arg(y).arg(_imageFormat);
}

Fact* OpenAIPMapProvider::tokenSetting() const
{
    return SettingsManager::instance()->appSettings()->openaipToken();
}

QString OpenAIPMapProvider::_getURL(int x, int y, int zoom) const
{
    const QString apiKey = tokenSetting()->rawValue().toString();

    QString url = _mapUrl.arg(zoom).arg(x).arg(y);

    if (!apiKey.isEmpty()) {
        url += QStringLiteral("?apiKey=%1").arg(apiKey);
    }

    return url;
}

bool OpenStreetMapProvider::isRefusalImage(QByteArrayView image) const
{
    // "418 Access blocked" and "403 Access blocked"
    return _isImage(image, 6672, "ed65ab236c17a3d866bd5e097c7a79b433b8bba2d590c8e5d3ff1649437c7ff1") ||
        _isImage(image, 6725, "109722facb0459991ce2c9983b3ae40232e84be7273aaa454071b50049e3d88b");
}

QString OpenStreetMapProvider::_getURL(int x, int y, int zoom) const
{
    return _mapUrl.arg(zoom).arg(x).arg(y);
}

QString OpenTopoMapProvider::_getURL(int x, int y, int zoom) const
{
    return _mapUrl.arg(zoom).arg(x).arg(y);
}

QString NSWTopoMapProvider::_getURL(int x, int y, int zoom) const
{
    return _mapUrl.arg(zoom).arg(y).arg(x);
}

QString StatkartMapProvider::_getURL(int x, int y, int zoom) const
{
    return _mapUrl.arg(_mapTypeId).arg(zoom).arg(y).arg(x);
}

QString EniroMapProvider::_getURL(int x, int y, int zoom) const
{
    return _mapUrl.arg(zoom).arg(x).arg((1 << zoom) - 1 - y).arg(_imageFormat);
}

QString SvalbardMapProvider::_getURL(int x, int y, int zoom) const
{
    return _mapUrl.arg(zoom).arg(y).arg(x);
}

Fact* VWorldMapProvider::tokenSetting() const
{
    return SettingsManager::instance()->appSettings()->vworldToken();
}

bool VWorldMapProvider::isConfigured() const
{
    return !tokenSetting()->rawValue().toString().isEmpty();
}

QString VWorldMapProvider::_getURL(int x, int y, int zoom) const
{
    if ((zoom < 5) || (zoom > maximumZoom())) {
        return QString();
    }

    const int gap = zoom - 6;

    const int x_min = static_cast<int>(53 * pow(2, gap));
    const int x_max = static_cast<int>((55 * pow(2, gap)) + (2 * gap - 1));
    if ((x < x_min) || (x > x_max)) {
        return QString();
    }

    const int y_min = static_cast<int>(22 * pow(2, gap));
    const int y_max = static_cast<int>((26 * pow(2, gap)) + (2 * gap - 1));
    if ((y < y_min) || (y > y_max)) {
        return QString();
    }

    if (!isConfigured()) {
        return QString();
    }
    const QString VWorldMapToken = tokenSetting()->rawValue().toString();
    return _mapUrl.arg(VWorldMapToken, _mapTypeId).arg(zoom).arg(y).arg(x).arg(_imageFormat);
}
