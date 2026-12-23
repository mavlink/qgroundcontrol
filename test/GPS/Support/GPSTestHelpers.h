#pragma once

#include <cstdint>
#include <functional>

#include <QtCore/QByteArray>
#include <QtCore/QCoreApplication>
#include <QtCore/QEvent>
#include <QtCore/QList>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtPositioning/QGeoPositionInfoSource>
#include <QtTest/QTest>

#include "GPSCorrectionManager.h"
#include "LogManager.h"
#include "MAVLinkLib.h"
#include "MonotonicClock.h"
#include "PositionManager.h"
#include "RTCMMessageCount.h"
#include "development/mavlink_msg_gnss_integrity.h"

/// Found by QCOMPARE through argument-dependent lookup when two message lists differ.
inline char* toString(const RTCMMessageCount& message)
{
    return QTest::toString(QStringLiteral("RTCM %1, count %2, interval %3 s").arg(message.messageId).arg(message.count).arg(message.intervalSeconds, 0, 'g', 15));
}

/// Fakes and helpers the GPS suites, and the vehicle, FollowMe and RemoteID suites, share.
namespace GPSTest {

/// The default scheduler's clock in milliseconds, for stamps that code without an injected scheduler compares.
inline qint64 nowMs()
{
    return static_cast<qint64>(MonotonicClock::nowUs() / 1000);
}

/// A platform position source whose updates and errors the test publishes.
class PositionSource : public QGeoPositionInfoSource
{
public:
    PositionSource()
        : QGeoPositionInfoSource(nullptr)
    {}

    QGeoPositionInfo lastKnownPosition(bool = false) const override { return lastKnown; }

    PositioningMethods supportedPositioningMethods() const override { return SatellitePositioningMethods; }

    int minimumUpdateInterval() const override { return 100; }

    Error error() const override { return NoError; }

    void startUpdates() override
    {
        active = true;
        ++starts;
    }

    void stopUpdates() override
    {
        active = false;
        if (onStop) {
            const auto callback = onStop;
            callback();
        }
    }

    void requestUpdate(int = 0) override {}

    void publish(const QGeoPositionInfo& position) { emit positionUpdated(position); }

    void fail(Error error) { emit errorOccurred(error); }

    bool active = false;
    int starts = 0;
    QGeoPositionInfo lastKnown;
    std::function<void()> onStop;
};

/// Pin a test source for one scope, then release it and restore the previous selection mode.
/// The manager and source must outlive the binding. Use an unoccupied source role.
class ScopedPositionSource
{
    Q_DISABLE_COPY_MOVE(ScopedPositionSource)

public:
    ScopedPositionSource(PositionManager& manager, PositionSource& device, GPSAltitudeDatum datum = GPSAltitudeDatum::Unknown)
        : _manager(manager)
    {
        _manager.setConfiguration({.sourceMode = PositionManager::SourceMode::InternalOnly, .receiver = _saved.receiver});
        _manager.setInternalPositionSource(&device, PositionManager::SourceStatus::WaitingForFix, false, datum);
    }

    ScopedPositionSource(PositionManager& manager, GPSSourceHealth& receiver, quint64 sessionId = 0, PositionManager::Receiver role = PositionManager::Receiver::Rtk)
        : _manager(manager)
    {
        _manager.setConfiguration({.sourceMode = PositionManager::SourceMode::ReceiverOnly, .receiver = role});
        _registration = _manager.registerReceiver(&receiver, sessionId, role);
    }

    ~ScopedPositionSource()
    {
        if (_registration) {
            _registration.reset();
        } else {
            _manager.setInternalPositionSource(nullptr, PositionManager::SourceStatus::NoSource);
        }
        _manager.setConfiguration(_saved);
    }

private:
    PositionManager& _manager;
    const PositionManager::Configuration _saved = _manager.configuration();
    std::unique_ptr<GPSPositionSourceHandle> _registration;
};

/// Delivers the queued signals and invocations already posted on this thread, without running the event loop.
inline void deliverQueuedCalls()
{
    QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
}

/// The debug messages @a category logged during the current test, in order. Enable the category with
/// TestFixtures::LoggingCategoryFixture first.
inline QStringList debugMessages(const QString& category)
{
    QStringList messages;
    for (const LogEntry& entry : LogManager::capturedMessages(category)) {
        if (entry.level == LogEntry::Debug) {
            messages.append(entry.message);
        }
    }
    return messages;
}

struct GNSSIntegrityFields
{
    uint8_t id = 0;
    uint8_t authentication = 0;
    uint8_t jamming = 0;
    uint8_t spoofing = 0;
    uint32_t systemErrors = 0;
    uint8_t correctionsQuality = 0;
};

inline mavlink_message_t gnssIntegrityMessage(const GNSSIntegrityFields& fields)
{
    mavlink_gnss_integrity_t report{};
    report.id = fields.id;
    report.authentication_state = fields.authentication;
    report.jamming_state = fields.jamming;
    report.spoofing_state = fields.spoofing;
    report.system_errors = fields.systemErrors;
    report.corrections_quality = fields.correctionsQuality;
    mavlink_message_t message{};
    mavlink_msg_gnss_integrity_encode(1, 1, &message, &report);
    return message;
}

/// GPS_RAW_INT and GPS2_RAW fields; unset fields are zero, as in a default-initialized message.
struct GPSRawFields
{
    int32_t latitudeE7 = 0;
    int32_t longitudeE7 = 0;
    int32_t altitudeMm = 0;
    uint8_t fixType = GPS_FIX_TYPE_NO_FIX;
    uint16_t eph = 0;
    uint16_t epv = 0;
    uint16_t cog = 0;
    uint8_t satellitesVisible = 0;
    uint16_t yaw = 0;
    uint32_t horizontalAccuracyMm = 0;
    uint32_t verticalAccuracyMm = 0;
    uint64_t timeUsec = 0;
};

enum class GPSReceiverIndex
{
    Primary,
    Secondary,
};

inline mavlink_message_t gpsRawMessage(const GPSRawFields& fields, GPSReceiverIndex receiver = GPSReceiverIndex::Primary, uint8_t systemId = 1, uint8_t componentId = 1)
{
    const auto fill = [&fields](auto& raw) {
        raw.time_usec = fields.timeUsec;
        raw.lat = fields.latitudeE7;
        raw.lon = fields.longitudeE7;
        raw.alt = fields.altitudeMm;
        raw.fix_type = fields.fixType;
        raw.eph = fields.eph;
        raw.epv = fields.epv;
        raw.cog = fields.cog;
        raw.satellites_visible = fields.satellitesVisible;
        raw.yaw = fields.yaw;
        raw.h_acc = fields.horizontalAccuracyMm;
        raw.v_acc = fields.verticalAccuracyMm;
    };
    mavlink_message_t message{};
    if (receiver == GPSReceiverIndex::Secondary) {
        mavlink_gps2_raw_t raw{};
        fill(raw);
        mavlink_msg_gps2_raw_encode(systemId, componentId, &message, &raw);
    } else {
        mavlink_gps_raw_int_t raw{};
        fill(raw);
        mavlink_msg_gps_raw_int_encode(systemId, componentId, &message, &raw);
    }
    return message;
}

/// An RTK report with a five-meter baseline and 17 satellites.
inline mavlink_message_t gpsRtkMessage(GPSReceiverIndex receiver = GPSReceiverIndex::Primary)
{
    const auto fill = [](auto& rtk) {
        rtk.baseline_a_mm = 3000;
        rtk.baseline_b_mm = -4000;
        rtk.baseline_c_mm = 0;
        rtk.rtk_rate = 1;
        rtk.nsats = 17;
    };
    mavlink_message_t message{};
    if (receiver == GPSReceiverIndex::Secondary) {
        mavlink_gps2_rtk_t rtk{};
        fill(rtk);
        mavlink_msg_gps2_rtk_encode(1, 1, &message, &rtk);
    } else {
        mavlink_gps_rtk_t rtk{};
        fill(rtk);
        mavlink_msg_gps_rtk_encode(1, 1, &message, &rtk);
    }
    return message;
}

/// Capture individual GPS_RTCM_DATA payloads, including empty terminators.
inline void captureVehiclePackets(GPSCorrectionManager& corrections, QList<QByteArray>& packets)
{
    corrections.rtcmMavlink()->setOutputProvider([&packets]() {
        return QList<RTCMMAVLink::Output>{{.send = [&packets](const GPSRTCMPacket& packet) {
            packets.append(packet.data);
            return true;
        }}};
    });
}

}  // namespace GPSTest
