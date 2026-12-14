#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdlib>

#include "Protocols/Support/ProtocolTestPackets.h"
#include "RTCMFramer.h"
#include "RTCMMsmHeader.h"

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
    const auto header = RTCMMsmHeader::fromFrame(GPSTest::rtcmBytes(payload));
    if (header) {
        const size_t cells = header->satelliteCount() * std::popcount(header->signalMask);
        if (cells > RTCMMsmHeader::MAX_CELLS || 169 + cells > size * 8 || (header->observedMask & ~header->satelliteMask) || (!cells && header->observedMask)) {
            std::abort();
        }
    }
    return 0;
}
