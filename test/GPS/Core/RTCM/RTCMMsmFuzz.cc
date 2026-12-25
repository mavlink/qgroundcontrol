#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdlib>

#include "RTCM/Support/RTCMTestFrames.h"
#include "RTCMFramer.h"
#include "RTCMMsmHeader.h"

namespace {

// Check each mask bit independently of the decoder's packed fields and row extraction.
void checkMeasurements(QByteArrayView payload, int type)
{
    const auto header = RTCMMsmHeader::fromFrame(GPSTest::rtcmBytes(payload));
    const auto set = [payload](int index) { return (static_cast<uint8_t>(payload[index / 8]) & (0x80 >> (index % 8))) != 0; };
    const auto bits = payload.size() * 8;
    bool complete = bits >= 169;
    int satellites = 0;
    int signalsPerSatellite = 0;
    int cells = 0;
    int active = 0;
    uint64_t observed = 0;
    if (complete) {
        for (int bit = 137; bit < 169; ++bit) {
            signalsPerSatellite += set(bit);
        }
        for (int satellite = 0; satellite < 64; ++satellite) {
            if (!set(73 + satellite)) {
                continue;
            }
            ++satellites;
            for (int signal = 0; signal < signalsPerSatellite; ++signal) {
                if (169 + cells >= bits || cells >= 64) {
                    complete = false;
                    break;
                }
                if (set(169 + cells)) {
                    ++active;
                    observed |= uint64_t{1} << (63 - satellite);
                }
                ++cells;
            }
        }
        complete = complete && bits >= 169 + cells + GPSTest::rtcmMsmMeasurementBits(type, satellites, active);
    }
    if (header.has_value() != complete ||
        (header && (header->satelliteCount() != satellites || std::popcount(header->signalMask) != signalsPerSatellite || header->observedMask != observed))) {
        std::abort();
    }
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    const QByteArrayView bytes(reinterpret_cast<const char*>(data), static_cast<qsizetype>(size));
    (void) RTCMMsmHeader::fromFrame(bytes);
    if (size < 2 || size > RTCMFramer::MAX_PAYLOAD_SIZE) {
        return 0;
    }

    // Preserve a valid message number and CRC so mutations reach the variable-length masks.
    QByteArray payload = bytes.toByteArray();
    const uint16_t id = 1071 + 10 * (data[0] % 7) + (data[1] % 7);
    payload[0] = static_cast<char>(id >> 4);
    payload[1] = static_cast<char>((id << 4) | (data[1] & 0x0f));
    checkMeasurements(payload, id % 10);
    return 0;
}
