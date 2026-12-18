#pragma once

#include <cstdint>

enum class BetaflightCustomMode : uint32_t
{
    Acro = 0,
    Angle,
    Horizon,
    AltHold,
    PosHold,
    Autopilot,
    Rtl,
    Failsafe,
    Guided,
    Takeoff,
    Land,
    Hold,
};
