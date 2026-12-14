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
    /// Admits one packet to a vehicle link; admission only, not physical delivery or receiver acknowledgement.
    using Output = std::function<bool(const GPSRTCMPacket&)>;
    using OutputProvider = std::function<QList<Output>()>;

    /// Submits to vehicleLinkOutputs() until setOutputProvider() replaces them.
    RTCMMAVLink();
    ~RTCMMAVLink();
    Q_DISABLE_COPY_MOVE(RTCMMAVLink)

    /// The distinct primary links of live vehicles, excluding log replay and high-latency links. Outputs hold their link weakly.
    [[nodiscard]] static OutputProvider vehicleLinkOutputs(GPSCorrectionSettings::CorrectionVehicles selection = GPSCorrectionSettings::AllVehicles);

    /// Primary GPS fixes of the selected vehicles with eligible links, including those sharing a link.
    [[nodiscard]] static QList<GPSCorrectionLossAlert::Vehicle> vehicleFixes(GPSCorrectionSettings::CorrectionVehicles selection);

    /// GPS_RTCM_DATA is a broadcast even when we choose only the active vehicle's primary link.
    bool activeLinkShared() const;
    void setVehicles(GPSCorrectionSettings::CorrectionVehicles selection) { _vehicles = selection; }

    quint64 totalBytesSubmitted() const { return _submittedBytes; }

    void setOutputProvider(OutputProvider provider);
    /// Packs @a data once and submits its packets to each output, stopping at the first packet an output refuses.
    /// Returns the bytes submitted.
    quint64 submitToOutputs(QByteArrayView data);

private:
    GPSCorrectionSettings::CorrectionVehicles _vehicles = GPSCorrectionSettings::AllVehicles;
    OutputProvider _outputProvider;
    quint64 _submittedBytes = 0;
    uint8_t _sequenceId = 0;
};
