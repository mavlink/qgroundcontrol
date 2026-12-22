#include "GPSReceiverDiagnostics.h"

#include <utility>

#include <QtCore/QDateTime>

#include "GPSReceiver.h"
#include "GPSReceiverDescriptor.h"

namespace {

struct FailureAdvice
{
    QString category;
    QString action;
};

FailureAdvice failureAdvice(GPSConnectionError error, bool unplugged)
{
    if (unplugged) {
        return {GPSReceiver::tr("Unplugged"), GPSReceiver::tr("Reconnect the receiver and check that the selected USB device returns.")};
    }
    switch (error) {
    case GPSConnectionError::OpenFailed:
        return {GPSReceiver::tr("Open failed"), GPSReceiver::tr("Check the address or serial port, access permissions and whether another program is using it.")};
    case GPSConnectionError::DetectionFailed:
        return {GPSReceiver::tr("Detection failed"), GPSReceiver::tr("Check the receiver type and baud rate. Select Passive to read an existing output stream.")};
    case GPSConnectionError::ConfigFailed:
        return {GPSReceiver::tr("Configuration failed"), GPSReceiver::tr("Check that the receiver supports the selected base mode and settings.")};
    case GPSConnectionError::ProtocolError:
        return {GPSReceiver::tr("Protocol error"), GPSReceiver::tr("Check the receiver's output protocol and baud rate.")};
    case GPSConnectionError::DeviceError:
        return {GPSReceiver::tr("Connection lost"), GPSReceiver::tr("Check receiver power, cabling and network connectivity.")};
    case GPSConnectionError::None:
    case GPSConnectionError::ConsentRequired:
        return {};
    }
    return {};
}

}  // namespace

void GPSReceiverHistory::start(qint64 now, GPSType type)
{
    if (_startMs < 0) {
        _startMs = now;
    }
    _type = type;
    ++_stats.attempts;
    _stats.detectionMs = -1;
    _stats.configurationMs = -1;
}

void GPSReceiverHistory::ready(qint64 now)
{
    _readyMs = now;
    _stats.guidance.clear();
    if (_lostMs >= 0) {
        _stats.recoveryMs = now - _lostMs;
        _lostMs = -1;
    }
}

void GPSReceiverHistory::_endUptime(qint64 now)
{
    if (_readyMs >= 0) {
        _connectedMs += now - _readyMs;
        _readyMs = -1;
    }
}

void GPSReceiverHistory::pause(qint64 now)
{
    _endUptime(now);
    if (_startMs >= 0) {
        _elapsedMs += now - _startMs;
        _startMs = -1;
    }
    _lostMs = -1;
}

void GPSReceiverHistory::failed(qint64 now, GPSConnectionError error, bool unplugged, const QString& detail, const GPSReceiverDiagnostics& timings)
{
    if (_readyMs >= 0) {
        _endUptime(now);
        ++_stats.interruptions;
        _stats.lastDisconnect = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
        _stats.recoveryMs = -1;
        _lostMs = now;
    }
    _stats.detectionMs = timings.detectionMs;
    _stats.configurationMs = timings.configurationMs;
    const auto advice = failureAdvice(error, unplugged);
    _stats.guidance = advice.action;
    const QString label = GPSReceiver::tr("Attempt %1 — %2").arg(_stats.attempts).arg(advice.category);
    _recent.prepend({now, label, detail.isEmpty() ? label : label + QStringLiteral(" — ") + detail});
    static constexpr qsizetype MAX_FAILURES = 5;
    if (_recent.size() > MAX_FAILURES) {
        _recent.removeLast();
    }
    _stats.failures.clear();
    for (const auto& failure : std::as_const(_recent)) {
        _stats.failures.append(failure.description);
    }
}

GPSReceiverDiagnostics GPSReceiverHistory::snapshot(qint64 now) const
{
    auto stats = _stats;
    const qint64 elapsed = _elapsedMs + (_startMs >= 0 ? now - _startMs : 0);
    const qint64 connected = _connectedMs + (_readyMs >= 0 ? now - _readyMs : 0);
    stats.connectedSeconds = connected / 1000;
    if (elapsed > 0) {
        stats.availabilityTenths = static_cast<int>((connected * 1000 + elapsed / 2) / elapsed);
    }
    if (_lostMs >= 0) {
        stats.outageSeconds = (now - _lostMs) / 1000;
    }
    static constexpr int FAILURE_THRESHOLD = 3;
    static constexpr qint64 FAILURE_WINDOW_MS = 60000;
    stats.unstable = _recent.size() >= FAILURE_THRESHOLD && now - _recent.at(FAILURE_THRESHOLD - 1).when < FAILURE_WINDOW_MS;
    return stats;
}

QString GPSReceiverHistory::report(const GPSReceiverDiagnostics& diagnostics, bool positionOnly) const
{
    // Only fixed labels and counters belong here. Transport errors and receiver identity can contain private data.
    const QString type = _type == GPSType::automatic ? GPSReceiver::tr("Automatic") : _type == GPSType::passive ? GPSReceiver::tr("Passive") : gpsReceiverName(_type);
    QStringList lines{positionOnly ? GPSReceiver::tr("Position receiver") : GPSReceiver::tr("Main GNSS receiver"), GPSReceiver::tr("Receiver type: %1").arg(type),
                      GPSReceiver::tr("Attempts: %1").arg(diagnostics.attempts), GPSReceiver::tr("Interruptions: %1").arg(diagnostics.interruptions)};
    const auto add = [&lines](const QString& format, qint64 value) {
        if (value >= 0) {
            lines.append(format.arg(value));
        }
    };
    add(GPSReceiver::tr("Retry in %1 s"), diagnostics.retrySeconds);
    add(GPSReceiver::tr("Detection: %1 ms"), diagnostics.detectionMs);
    add(GPSReceiver::tr("Configuration: %1 ms"), diagnostics.configurationMs);
    add(GPSReceiver::tr("First fix: %1 ms"), diagnostics.firstFixMs);
    add(GPSReceiver::tr("Uptime: %1 s"), diagnostics.uptimeSeconds);
    add(GPSReceiver::tr("Last GNSS data: %1 s ago"), diagnostics.messageAgeSeconds);
    add(GPSReceiver::tr("Connected time: %1 s"), diagnostics.connectedSeconds);
    add(GPSReceiver::tr("Outage: %1 s"), diagnostics.outageSeconds);
    add(GPSReceiver::tr("Recovery: %1 ms"), diagnostics.recoveryMs);
    if (diagnostics.availabilityTenths >= 0) {
        lines.append(GPSReceiver::tr("Availability: %1%").arg(diagnostics.availabilityTenths / 10.0, 0, 'f', 1));
    }
    if (diagnostics.unstable) {
        lines.append(GPSReceiver::tr("Unstable connection"));
    }
    for (const auto& failure : _recent) {
        lines.append(failure.label);
    }
    return lines.join(QLatin1Char('\n'));
}
