#include "TianDiTuProvider.h"

#include "AppSettings.h"
#include "SettingsManager.h"

Fact* TianDiTuProvider::tokenSetting() const
{
    return SettingsManager::instance()->appSettings()->tiandituToken();
}

bool TianDiTuProvider::isConfigured() const
{
    return !tokenSetting()->rawValue().toString().isEmpty();
}

QString TianDiTuProvider::_getURL(int x, int y, int zoom) const
{
    //"https://t%1.tianditu.gov.cn/DataServer?tk=%2&T=%3&x=%4&y=%5&l=%6"
    if (!isConfigured()) {
        return QString();
    }
    const QString tiandituToken = tokenSetting()->rawValue().toString();
    return _mapUrl.arg(_getServerNum(x, y, 8)).arg(tiandituToken).arg(_mapType).arg(x).arg(y).arg(zoom);
}
