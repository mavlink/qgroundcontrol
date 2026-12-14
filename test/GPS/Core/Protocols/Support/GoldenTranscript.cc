#include "GoldenTranscript.h"

#include <algorithm>
#include <span>
#include <type_traits>
#include <utility>

#include "GPSDriver.h"
#include "GPSProtocolRuntime.h"
#include "GPSReceiverDetector.h"
#include "GPSReceiverFamilies.h"
#include "Protocols/Support/GPSModelViolations.h"
#include "Protocols/Support/GPSProtocolTestBase.h"
#include "Protocols/Support/GPSTestClock.h"
#include "Protocols/Support/ReceiverBench.h"
#include "Protocols/Support/ScriptedReceiver.h"

using namespace GPSTest;

namespace GPSTest::Golden {
namespace {

Failure failureOf(GPSProtocolError error)
{
    switch (error) {
    case GPSProtocolError::None:
        return Failure::None;
    case GPSProtocolError::Cancelled:
        return Failure::Cancelled;
    case GPSProtocolError::Transport:
        return Failure::Transport;
    case GPSProtocolError::Protocol:
        return Failure::Protocol;
    case GPSProtocolError::InvalidArgument:
        return Failure::InvalidArgument;
    case GPSProtocolError::ConsentRequired:
        return Failure::ConsentRequired;
    }
    return Failure::Protocol;
}

Event eventOf(const GPSProtocolEvent& decoded)
{
    return std::visit(
        [](const auto& report) -> Event {
            using Report = std::decay_t<decltype(report)>;
            if constexpr (std::is_same_v<Report, GPSDecodedPosition>) {
                return Position{report.navigation, report.velocityValid};
            } else if constexpr (std::is_same_v<Report, GPSIntegrityReport>) {
                return report;
            } else if constexpr (std::is_same_v<Report, GPSDecodedSatellites>) {
                Satellites satellites{.fullSnapshot = report.fullSnapshot};
                const size_t count = std::min<size_t>(report.count, report.constellations.size());
                for (size_t index = 0; index < count; ++index) {
                    const auto& system = report.constellations[index];
                    satellites.systems.push_back({system.constellation, system.inView, system.inUse, system.inViewTimestampUs, system.inUseTimestampUs});
                }
                return satellites;
            } else if constexpr (std::is_same_v<Report, GPSDecodedSatelliteUsage>) {
                return SatelliteUsage{report.timestampUs, report.usedCount};
            } else if constexpr (std::is_same_v<Report, GPSSurveyReport>) {
                return Survey{report.timestampUs, report};
            } else if constexpr (std::is_same_v<Report, GPSRTCMFrame>) {
                return RTCM{report.bytes};
            } else {
                return report;
            }
        },
        decoded);
}

/// Records the driver's transport calls, protocol events and actual RTCM delivery in wire order.
class Session final : public GPSTransport
{
public:
    Session(const Scenario& scenario, const Link& link, Run& run)
        : GPSTransport(link.receiver.cancelToken())
        , _link(link)
        , _run(run)
        , _driver(scenario.type, *this, scenario.config, _sinks(), _clock(), _observer())
    {
        link.receiver.setClock(&link.clock);
    }

    Phase phase = Phase::Configure;
    bool offline = false;
    int transportCalls = 0;
    std::vector<Event>* events = nullptr;

    bool configure()
    {
        _run.startedAtUs = _link.clock.nowUs();
        _run.configured = _driver.configure();
        _run.configuredAtUs = _link.clock.nowUs();
        _run.error = _driver.configurationError();
        if (!_run.configured) {
            runtime = nullptr;
        }
        return _run.configured;
    }

    GPSReceiveResult receive() { return _driver.receiveOutcome(RECEIVE_TIMEOUT); }
    GPSProtocolRuntime* runtime = nullptr;

    GPSOpenResult open() override { return _link.receiver.open(); }
    bool fatalError() const override { return _link.receiver.fatalError(); }
    unsigned fixedBaudrate() const override { return _link.receiver.fixedBaudrate(); }
    std::chrono::milliseconds configurationWriteTimeout() const override { return _link.receiver.configurationWriteTimeout(); }

    GPSReadResult read(std::span<uint8_t> bytes, std::chrono::milliseconds timeout) override
    {
        if (offline) {
            ++transportCalls;
            return {GPSReadStatus::Error};
        }
        return _link.receiver.read(bytes, timeout);
    }

    bool setBaudrate(unsigned rate) override
    {
        if (offline) {
            ++transportCalls;
            return false;
        }
        const bool accepted = _link.receiver.setBaudrate(rate);
        _run.records.push_back({phase, Baud{rate, accepted ? GPSBaudStatus::Configured : GPSBaudStatus::Unsupported}});
        return accepted;
    }

protected:
    GPSWriteResult writeExpired(QByteArrayView bytes) override { return writeData(bytes, QDeadlineTimer(configurationWriteTimeout(), Qt::PreciseTimer)); }

    GPSWriteResult writeData(QByteArrayView bytes, QDeadlineTimer deadline) override
    {
        if (offline) {
            ++transportCalls;
            return {GPSWriteStatus::Error};
        }
        const auto result = _link.receiver.write(bytes, deadline);
        _run.records.push_back({phase, Write{bytes.toByteArray(), result.status, result.acceptedBytes, result.writtenBytes}});
        return result;
    }

private:
    GPSClock _clock()
    {
        GPSClock clock = _link.clock.source();
        clock.wait = [this](std::chrono::microseconds duration) {
            if (offline) {
                ++transportCalls;
                return true;
            }
            if (_link.wait) {
                return _link.wait(duration);
            }
            _link.clock.advanceBy(duration);
            return true;
        };
        return clock;
    }

    GPSDriverObserver _observer()
    {
        GPSDriverObserver observer;
        observer.commandFinished = [this](const GPSConfigurationEvidence& command) { _run.records.push_back({phase, command}); };
        observer.detected = [this](const GPSReceiverDetection& detection, unsigned requested) {
            _run.requestedBaud = requested;
            _run.detectionRecords = _run.records.size();
            _run.failure = failureOf(detection.error);
            if (detection.found()) {
                _run.detected = detection.family->type;
                _run.detectedBaud = detection.baud;
                _run.detectedEvidence = detection.evidence;
            }
        };
        observer.configured = [this](GPSProtocolRuntime& configured, unsigned requested, unsigned baud) {
            runtime = &configured;
            _run.requestedBaud = requested;
            _run.baud = baud;
            _run.failure = failureOf(configured.error());
            _run.ready = configured.receiverReady();
            _run.identity = configured.identity();
        };
        observer.decoded = [this](const GPSProtocolEvent& decoded) {
            Event event = eventOf(decoded);
            if (auto* rtcm = std::get_if<RTCM>(&event)) {
                rtcm->forwarded = false;
            }
            if (events) {
                events->push_back(std::move(event));
            } else {
                _run.records.push_back({phase, std::move(event)});
            }
        };
        return observer;
    }

    GPSDriverSinks _sinks()
    {
        GPSDriverSinks sinks;
        sinks.onRTCM = [this](const QByteArray& frame) {
            // The observer records each event immediately before the driver dispatches it, even within a batch.
            Event* event = nullptr;
            if (events && !events->empty()) {
                event = &events->back();
            } else if (!events && !_run.records.empty()) {
                event = std::get_if<Event>(&_run.records.back().value);
            }
            auto* rtcm = std::get_if<RTCM>(event);
            if (!rtcm || rtcm->frame != frame || rtcm->forwarded != false) {
                ModelViolations::record("RTCM delivered without its decoded frame");
                return;
            }
            rtcm->forwarded = true;
        };
        return sinks;
    }

    const Link& _link;
    Run& _run;
    GPSDriver _driver;
};

/// Decodes @a bytes in chunks with the receiver unreachable, then nothing after FRESHNESS_HORIZON.
void decodeOffline(GPSProtocolRuntime& runtime, const Link& link, QByteArrayView bytes, qsizetype chunk, std::vector<Event>*& events, Decode& result)
{
    events = &result.events;
    const auto* data = reinterpret_cast<const uint8_t*>(bytes.data());
    for (qsizetype offset = 0; offset < bytes.size();) {
        const qsizetype count = chunk > 0 ? std::min(chunk, bytes.size() - offset) : bytes.size() - offset;
        (void) runtime.consume({data + offset, static_cast<size_t>(count)});
        offset += count;
    }
    link.clock.advanceBy(static_cast<uint64_t>(FRESHNESS_HORIZON.count()));
    events = &result.expired;
    (void) runtime.consume({});
}

}  // namespace

Run runGolden(const Scenario& scenario, const Link& link)
{
    // Diagnostics are not transcribed; failure scenarios warn by design.
    const GPSProtocolLogCapture diagnostics;
    Run run;
    Session session(scenario, link, run);
    if (!session.configure()) {
        return run;
    }
    session.phase = Phase::Stream;
    GPSReceiveResult outcome;
    for (const auto& step : scenario.stream) {
        if (!step.bytes.isEmpty()) {
            link.receiver.queueReply(step.bytes);
        }
        const uint64_t until = link.clock.nowUs() + static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(step.duration).count());
        do {
            outcome = session.receive();
            ++run.receiveCalls;
        } while (outcome.error == GPSProtocolError::None && link.clock.nowUs() < until && run.receiveCalls < MAX_RECEIVE_CALLS);
        if (outcome.error != GPSProtocolError::None || run.receiveCalls >= MAX_RECEIVE_CALLS) {
            break;
        }
    }
    run.streamFailure = failureOf(outcome.error);
    run.streamReady = session.runtime->receiverReady();
    return run;
}

Decode decodeGolden(const Scenario& setup, const Link& link, QByteArrayView bytes, qsizetype chunk)
{
    const GPSProtocolLogCapture diagnostics;
    Decode result;
    Run run;
    Session session(setup, link, run);
    result.configured = session.configure();
    if (result.configured) {
        session.offline = true;
        decodeOffline(*session.runtime, link, bytes, chunk, session.events, result);
        result.transportCalls = session.transportCalls;
    }
    return result;
}

Decode armedDecodeGolden(const Scenario& setup, const Link& link, QByteArrayView bytes, qsizetype chunk)
{
    const GPSProtocolLogCapture diagnostics;
    Decode result;
    const GPSReceiverFamily* family = gpsReceiverFamily(setup.type);
    if (!family) {
        return result;
    }
    std::vector<Event>* events = nullptr;
    GPSRuntimeObserver observer;
    observer.decoded = [&events](const GPSEventBatch& batch) {
        for (const auto& event : batch.events) {
            events->push_back(eventOf(event));
        }
    };
    GPSProtocolRuntime runtime(*family, makeDecoderOnlyIO(link.clock), std::move(observer));
    result.configured = runtime.armDecodeOnly({.base = setup.config.base, .allowPersistentChanges = setup.config.allowPersistentChanges});
    if (result.configured) {
        decodeOffline(runtime, link, bytes, chunk, events, result);
    }
    return result;
}

}  // namespace GPSTest::Golden
