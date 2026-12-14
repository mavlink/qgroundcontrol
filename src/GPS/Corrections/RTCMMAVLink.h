#pragma once

#include <functional>

#include <QtCore/QByteArrayView>
#include <QtCore/QList>

#include "GPSCorrectionLossAlert.h"
#include "GPSCorrectionSettings.h"
#include "RTCMMAVLinkPacket.h"

class RTCMMAVLink
{
public:
    using VehicleFix = GPSCorrectionLossAlert::Vehicle;

    struct Output
    {
        std::function<bool(const GPSRTCMPacket&)> send;
        QList<VehicleFix> vehicles{};
    };

    /// Queue admission per distinct link. A complete frame includes any required empty terminator.
    struct Submission
    {
        quint64 bytes = 0;
        quint64 complete = 0;
        quint64 incomplete = 0;
        QList<VehicleFix> vehicles;
    };

    using OutputProvider = std::function<QList<Output>()>;

    RTCMMAVLink();
    ~RTCMMAVLink();
    Q_DISABLE_COPY_MOVE(RTCMMAVLink)

    /// The distinct primary links of live vehicles, excluding log replay and high-latency links. Outputs hold their link weakly.
    [[nodiscard]] QList<Output> outputs() const { return _outputProvider ? _outputProvider() : QList<Output>{}; }

    /// GPS_RTCM_DATA is a broadcast even when we choose only the active vehicle's primary link.
    bool activeLinkShared() const;
    void setVehicles(GPSCorrectionSettings::CorrectionVehicles selection) { _vehicles = selection; }

    quint64 totalBytesSubmitted() const { return _submittedBytes; }

    void setOutputProvider(OutputProvider provider);
    /// Packs @a data once and submits its packets to each output, stopping at the first packet an output refuses.
    Submission submitToOutputs(QByteArrayView data);

private:
    GPSCorrectionSettings::CorrectionVehicles _vehicles = GPSCorrectionSettings::AllVehicles;
    OutputProvider _outputProvider;
    quint64 _submittedBytes = 0;
    uint8_t _sequenceId = 0;
};
