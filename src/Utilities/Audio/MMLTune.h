#pragma once

#include <string_view>
#include <vector>

/// A tune string as carried by PLAY_TUNE, in the MAVLink QBasic 1.1 PLAY format
/// (https://mavlink.io/en/services/tune.html#mavlink_qbasic_play), parsed into the tones to play.
///
/// This follows ArduPilot's libraries/AP_Notify/MMLPlayer.cpp, including its quirks, so that a tune sounds the
/// same here as on the vehicle's buzzer: octave 4's A is 1760 Hz, and the tune ends at the first thing which is
/// not understood.
class MMLTune
{
public:
    struct Tone
    {
        double frequency = 0.0;  ///< Hz, 0 for a rest
        double duration = 0.0;   ///< seconds
        double volume = 0.0;     ///< 0.0 - 1.0
    };

    [[nodiscard]] static MMLTune parse(std::string_view tune);

    [[nodiscard]] const std::vector<Tone>& tones() const { return _tones; }

    /// True if the tune plays until it is stopped or replaced.
    [[nodiscard]] bool repeats() const { return _repeats; }

    /// Length of one play-through in seconds.
    [[nodiscard]] double duration() const;

private:
    std::vector<Tone> _tones;
    bool _repeats = false;
};
