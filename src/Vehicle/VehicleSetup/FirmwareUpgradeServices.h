#pragma once

#include "QGCMAVLink.h"

class FirmwareUpgradeServices
{
public:
    struct Provider
    {
        bool (*firmwareClassSupported)(QGCMAVLink::FirmwareClass_t);
        void (*cacheParameterMetaDataFile)(MAV_AUTOPILOT, const QString&);
    };

    static void setProvider(Provider provider) { _provider = provider; }

    static bool firmwareClassSupported(QGCMAVLink::FirmwareClass_t firmwareClass) { return _provider.firmwareClassSupported && _provider.firmwareClassSupported(firmwareClass); }

    static void cacheParameterMetaDataFile(MAV_AUTOPILOT firmwareType, const QString& filename)
    {
        if (_provider.cacheParameterMetaDataFile) {
            _provider.cacheParameterMetaDataFile(firmwareType, filename);
        }
    }

private:
    static inline Provider _provider{};
};
