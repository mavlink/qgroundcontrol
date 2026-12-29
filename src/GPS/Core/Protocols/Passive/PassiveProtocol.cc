#include <algorithm>
#include <array>
#include <chrono>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>
#include <variant>

#include "GPSCommandChannel.h"
#include "GPSFamilyProtocol.h"
#include "GPSNMEAStream.h"
#include "GPSProtocolRuntime.h"
#include "GPSReceiverFamilies.h"
#include "MonotonicClock.h"
#include "NMEASentence.h"
#include "QGCLoggingCategory.h"
#include "SBF/SBFBlocks.h"
#include "Unicore/UnicoreHeading.h"

QGC_LOGGING_CATEGORY(PassiveProtocolLog, "GPS.Protocols.Passive")

namespace {

/// Standard NMEA, decoded as the ASCII families decode it, and the heading log Unicore receivers send among it.
class NMEAProtocol final : public GPSFamilyProtocol
{
public:
    bool configure(GPSCommandChannel&, GPSConfig, unsigned&) override { return false; }

    GPSReceiveUpdates onFrame(const GPSFrame& frame, GPSDecodeContext& context) override
    {
        return _stream.onFrame(frame, context, [&context](std::string_view line) {
            const auto heading = Unicore::heading(line);
            if (!heading) {
                return GPSReceiveUpdates{};
            }
            context.publishHeading(heading->degrees, heading->accuracyDegrees);
            return GPSReceiveUpdates(GPSReceiveUpdate::Activity);
        });
    }

    void flush(GPSDecodeContext& context) override { _stream.flush(context); }

    [[nodiscard]] const GPSNMEAStream& stream() const { return _stream; }

private:
    GPSNMEAStream _stream;
};

const GPSReceiverFamily NMEA_FAMILY{
    .type = GPSType::passive,
    .logCategory = &PassiveProtocolLog,
    .stream = {.framers = GPSFrameKind::ASCIILine, .enabled = GPSFrameKind::ASCIILine},
    .create = &gpsCreateProtocol<NMEAProtocol>,
};

bool nmeaLine(const GPSFrame& frame)
{
    return NMEA::isStandardSentence(frame.text()) || Unicore::heading(frame.text());
}

bool checkedBlock(const GPSFrame& frame)
{
    return SBF::checkedHeader(frame.bytes).has_value();
}

/// One protocol passive input recognises, decoded by a decode-only runtime of its family.
struct PassiveInput
{
    const GPSReceiverFamily* family;
    GPSFrameKinds frames;
    /// Whether a frame of these kinds belongs to the protocol; null accepts every one.
    bool (*accepts)(const GPSFrame& frame) = nullptr;
};

/// The protocols passive input recognises. Standard NMEA comes first: its stream paces receive().
constexpr std::array INPUTS{
    PassiveInput{&NMEA_FAMILY, GPSFrameKind::ASCIILine, &nmeaLine},
    PassiveInput{&UBX::FAMILY, GPSFrameKind::UBX},
    PassiveInput{&SBF::FAMILY, GPSFrameKind::SBF, &checkedBlock},
};
static_assert(INPUTS.front().family == &NMEA_FAMILY);

/// RTCM3, which passive input forwards, and the frames of every input.
constexpr GPSFrameKinds inputFrames()
{
    GPSFrameKinds frames = GPSFrameKind::RTCM3;
    for (const auto& input : INPUTS) {
        frames |= input.frames;
    }
    return frames;
}

/// Decodes whichever protocol of INPUTS the receiver sends, each with a decode-only runtime of its own, and forwards
/// RTCM3. Positions, satellites and integrity come from one protocol only: the first one recognised, until another
/// delivers a position while it has delivered none for Passive::SOURCE_TIMEOUT. NMEA reports the position a base holds
/// as an ordinary fix, so another protocol's word that it is held also applies to the published one. It never sends anything: the decode-only
/// runtimes have no transport, and configuration only sets the local link's rate.
class PassiveProtocol final : public GPSFamilyProtocol
{
public:
    PassiveProtocol() { _reset(); }

    void inputDiscontinuity() override { _reset(); }

    bool configure(GPSCommandChannel& channel, GPSConfig, unsigned& baud) override
    {
        _ready = false;
        _reset();
        channel.stream().reset();
        _listenedRate = 0;
        if (!baud) {
            baud = _listenForRate(channel);
            if (!baud) {
                return false;
            }
        } else if (!channel.setBaudrate(baud)) {
            channel.failControl(QStringLiteral("The link cannot run at %1 baud").arg(baud));
            return false;
        }
        _ready = true;
        return true;
    }

    GPSReceiveUpdates onFrame(const GPSFrame& frame, GPSDecodeContext& context) override
    {
        _context = &context;
        if (frame.kind == GPSFrameKind::RTCM3) {
            _heard = true;
            context.publishRTCM(frame.bytes);
            return {};
        }
        const auto input = _inputOf(frame);
        if (!input) {
            return {};
        }
        _heard = true;
        if (!_followed) {
            _follow(*input);
        }
        (void) _inputs[*input].runtime->consumeFrame(frame);
        // A frame ends the receive cycle that listens for it, whether or not its decoder reports an update.
        return _listening ? GPSReceiveUpdates(GPSReceiveUpdate::Activity) : GPSReceiveUpdates{};
    }

    void flush(GPSDecodeContext& context) override
    {
        _context = &context;
        for (const auto& input : _inputs) {
            (void) input.runtime->consume({});
        }
    }

    bool receiverReady() const override { return _ready; }

    QString identity() const override { return _listenedRate ? QStringLiteral("Found at %1 baud").arg(_listenedRate) : QString(); }

    GPSReceiveUpdates receive(GPSCommandChannel& channel, std::chrono::milliseconds timeout) override
    {
        const auto& nmea = static_cast<const NMEAProtocol&>(_inputs.front().runtime->protocol()).stream();
        // A sender change during the read can replace the NMEA decoder.
        return GPSFamilyProtocol::receive(channel, nmea.limitReceiveTimeout(timeout, channel.nowUs()));
    }

private:
    struct Input
    {
        std::unique_ptr<GPSProtocolRuntime> runtime;
        uint64_t lastPositionUs = 0;
        /// Whether that position was one the receiver holds.
        bool holdsPosition = false;
    };

    unsigned _listenForRate(GPSCommandChannel& channel)
    {
        _listening = true;
        const GPSBaudDetection listened = channel.detectBaud(Passive::LISTEN_RATES, 0, [this, &channel] {
            // What the receiver sent at another rate is noise, which may have left a framer inside a frame.
            channel.stream().reset();
            _heard = false;
            return channel.receiveUntil([this] { return _heard; }, Passive::LISTEN_WINDOW) ? GPSBaudProbe::Found : GPSBaudProbe::TryNext;
        });
        _listening = false;
        if (!listened.found) {
            // A link failure or a stop is already recorded, and stays.
            channel.failControl(listened.probed.empty() ? QStringLiteral("The link cannot run at any of the supported baud rates")
                                                        : QStringLiteral("No NMEA, UBX, SBF or RTCM output arrived at %1 baud. Select the receiver's baud "
                                                                         "rate if it reports less often than every two seconds")
                                                              .arg(gpsRateList(listened.probed)));
            return 0;
        }
        _listenedRate = listened.baud;
        qCDebug(PassiveProtocolLog) << "Passive input found at" << _listenedRate << "baud";
        return _listenedRate;
    }

    static std::optional<size_t> _inputOf(const GPSFrame& frame)
    {
        for (size_t index = 0; index < INPUTS.size(); ++index) {
            const auto& input = INPUTS[index];
            if (input.frames.testFlag(frame.kind) && (!input.accepts || input.accepts(frame))) {
                return index;
            }
        }
        return std::nullopt;
    }

    void _reset()
    {
        _followed.reset();
        for (size_t index = 0; index < INPUTS.size(); ++index) {
            GPSRuntimeIO io;
            io.clock.nowUs = [this] { return _context ? _context->nowUs() : 0; };
            GPSRuntimeObserver observer;
            observer.decoded = [this, index](const GPSEventBatch& batch) { _received(index, batch); };
            _inputs[index] = {
                .runtime = std::make_unique<GPSProtocolRuntime>(*INPUTS[index].family, std::move(io), std::move(observer)), .lastPositionUs = 0, .holdsPosition = false};
            _inputs[index].runtime->armNavigationDecode();
        }
    }

    static bool _isHeldPosition(const GPSProtocolEvent& event)
    {
        const auto* const position = std::get_if<GPSDecodedPosition>(&event);
        return position && position->navigation.fixType == GPSFixQuality::Static;
    }

    void _received(size_t index, const GPSEventBatch& batch)
    {
        if (batch.updates.testFlag(GPSReceiveUpdate::Position)) {
            const uint64_t now = _context->nowUs();
            _inputs[index].lastPositionUs = now;
            _inputs[index].holdsPosition = std::ranges::any_of(batch.events, &_isHeldPosition);
            if (!_followed || (*_followed != index && !MonotonicClock::fresh(_inputs[*_followed].lastPositionUs, now, Passive::SOURCE_TIMEOUT))) {
                _follow(index);
            }
        }
        if (_followed != index) {
            return;
        }
        const uint64_t now = _context->nowUs();
        const bool held =
            std::ranges::any_of(_inputs, [now](const Input& input) { return input.holdsPosition && MonotonicClock::fresh(input.lastPositionUs, now, Passive::SOURCE_TIMEOUT); });
        for (GPSProtocolEvent event : batch.events) {
            if (auto* const position = std::get_if<GPSDecodedPosition>(&event); held && position) {
                auto& fix = position->navigation.fixType;
                if (fix == GPSFixQuality::Fix2D || fix == GPSFixQuality::Fix3D) {
                    fix = GPSFixQuality::Static;
                }
            }
            _context->publishAsReceived(std::move(event));
        }
        _context->markUpdates(batch.updates);
    }

    void _follow(size_t index)
    {
        _followed = index;
        // The NMEA decoder's family is passive, which reports standard NMEA.
        const GPSType family = INPUTS[index].family->type;
        qCDebug(PassiveProtocolLog) << "Passive input decodes" << family;
        _context->publishAsReceived(GPSInputProtocol{family});
    }

    std::array<Input, INPUTS.size()> _inputs;
    std::optional<size_t> _followed;
    GPSDecodeContext* _context = nullptr;
    bool _ready = false;
    bool _listening = false;
    bool _heard = false;
    unsigned _listenedRate = 0;
};

}  // namespace

namespace Passive {

const GPSReceiverFamily FAMILY{
    .type = GPSType::passive,
    .logCategory = &PassiveProtocolLog,
    .stream = {.framers = inputFrames(), .enabled = inputFrames(), .shareSBFSync = true},
    .create = &gpsCreateProtocol<PassiveProtocol>,
};

}  // namespace Passive
