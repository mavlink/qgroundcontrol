#pragma once

#include <cstdint>
#include <limits>

class MAVLinkChannelPool
{
public:
    static constexpr uint8_t InvalidChannel = std::numeric_limits<uint8_t>::max();

    uint8_t allocate();
    void release(uint8_t channel);

private:
    uint32_t _used = 1;  // Channel zero is reserved.
};
