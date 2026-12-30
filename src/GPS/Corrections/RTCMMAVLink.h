#pragma once

#include <chrono>
#include <functional>
#include <memory>
#include <optional>

#include <QtCore/QByteArrayView>
#include <QtCore/QList>
#include <QtCore/QString>

#include "GPSCorrectionLossAlert.h"
#include "GPSCorrectionSettings.h"
#include "RTCMLinkLimiter.h"
#include "RTCMMAVLinkPacket.h"

class LinkConfiguration;
class LinkInterface;

class RTCMMAVLink
{
public:
    using VehicleFix = GPSCorrectionLossAlert::Vehicle;

    struct Output
    {
        std::function<bool(const GPSRTCMPacket&)> send;
        QList<VehicleFix> vehicles{};
        QString linkName{};
        RTCMLinkLimiter::Load load{};
        /// Tells links apart between frames; never dereferenced.
        const void* link = nullptr;
    };

    /// Queue admission per distinct link. A complete frame includes any required empty terminator. A frame that a slow
    /// link skips to keep up is neither complete nor incomplete.
    struct Submission
    {
        quint64 bytes = 0;
        quint64 complete = 0;
        quint64 incomplete = 0;
        /// What the frame takes on each link, with its MAVLink framing; 0 without a link.
        quint64 lineBytes = 0;
        QList<VehicleFix> vehicles;
    };

    /// Whether corrections may go over a link with @a config: not for a log replay, a high-latency link or no link.
    [[nodiscard]] static bool acceptsCorrections(const LinkConfiguration* config);
    [[nodiscard]] static bool acceptsCorrections(const std::shared_ptr<LinkInterface>& link);

    /// A weak destination for a connected link that accepts corrections.
    [[nodiscard]] static std::optional<Output> outputForLink(const std::shared_ptr<LinkInterface>& link);

    using OutputProvider = std::function<QList<Output>()>;

    RTCMMAVLink();
    ~RTCMMAVLink();
    Q_DISABLE_COPY_MOVE(RTCMMAVLink)

    /// The distinct primary links of live vehicles, excluding log replay and high-latency links. Outputs hold their link weakly.
    [[nodiscard]] QList<Output> outputs() const { return _outputProvider ? _outputProvider() : QList<Output>{}; }

    /// GPS_RTCM_DATA is a broadcast even when we choose only the active vehicle's primary link.
    bool activeLinkShared() const;
    GPSCorrectionSettings::CorrectionVehicles vehicles() const { return _vehicles; }
    void setVehicles(GPSCorrectionSettings::CorrectionVehicles selection) { _vehicles = selection; }

    quint64 totalBytesSubmitted() const { return _submittedBytes; }

    void setOutputProvider(OutputProvider provider, std::function<bool()> sharedLinkCheck = {});
    /// Packs @a data once and submits its packets to each output that keeps up at @a now, stopping at the first packet
    /// an output refuses.
    Submission submitToOutputs(QByteArrayView data, std::chrono::milliseconds now);

    /// Whether the link of @a output keeps skipping corrections because it reports being behind.
    bool congested(const Output& output, std::chrono::milliseconds now) const { return _limiter.congested(output.link, now); }

private:
    GPSCorrectionSettings::CorrectionVehicles _vehicles = GPSCorrectionSettings::AllVehicles;
    OutputProvider _outputProvider;
    std::function<bool()> _activeLinkShared;
    RTCMLinkLimiter _limiter;
    quint64 _submittedBytes = 0;
    uint8_t _sequenceId = 0;
};
