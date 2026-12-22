#include "GPSReceiverMemory.h"

#include <QtCore/QSettings>
#include <QtCore/QStringList>

#include "GPSReceiverDescriptor.h"
#include "QGCFileHelper.h"

namespace {

constexpr unsigned MAX_DETECTION_MISSES = 3;

}  // namespace

GPSReceiverMemory::GPSReceiverMemory(const QString& source, bool passive)
{
    const QString hash = QGCFileHelper::computeHash(source.toUtf8());
    _detectionKey = (passive ? QStringLiteral("GPS/Detection/Passive/") : QStringLiteral("GPS/Detection/Base/")) + hash;
    _baseKey = QStringLiteral("GPS/BaseReceiver/") + hash;
}

GPSReceiverMemory::Detection GPSReceiverMemory::detection(GPSType type) const
{
    const auto values = QSettings().value(_detectionKey).toStringList();
    if (values.size() != 2 && values.size() != 3) {
        return {};
    }
    const auto family = gpsReceiverTypeForManufacturer(values[0].toInt());
    const unsigned baud = values[1].toUInt();
    if (!family || *family == GPSType::automatic || !gpsValidExplicitBaudRate(baud)) {
        return {};
    }
    if (type == GPSType::automatic ? *family == GPSType::passive : *family != type) {
        return {};
    }
    bool valid = false;
    const unsigned misses = values.value(2).toUInt(&valid);
    if (values.size() == 3 && (!valid || misses >= MAX_DETECTION_MISSES)) {
        return {};
    }
    return {{*family, baud}, misses};
}

void GPSReceiverMemory::_storeDetection(const Detection& detection) const
{
    const auto& [hint, misses] = detection;
    if (hint.family == GPSType::automatic || !gpsValidExplicitBaudRate(hint.baud)) {
        return;
    }
    if (misses >= MAX_DETECTION_MISSES) {
        QSettings().remove(_detectionKey);
        return;
    }
    QStringList values{QString::number(gpsReceiverManufacturerForType(hint.family)), QString::number(hint.baud)};
    if (misses) {
        values.append(QString::number(misses));
    }
    QSettings().setValue(_detectionKey, values);
}

GPSKnownReceiver GPSReceiverMemory::base(GPSType type) const
{
    const auto values = QSettings().value(_baseKey).toStringList();
    if (values.size() != 2) {
        return {};
    }
    const auto family = gpsReceiverTypeForManufacturer(values[0].toInt());
    if (!family || (type != GPSType::automatic && *family != type)) {
        return {};
    }
    return {*family, values[1]};
}

void GPSReceiverMemory::saveBase(const GPSKnownReceiver& base) const
{
    QSettings().setValue(_baseKey, QStringList{QString::number(gpsReceiverManufacturerForType(base.family)), base.identity});
}
