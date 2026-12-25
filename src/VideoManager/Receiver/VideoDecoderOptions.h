#pragma once

#include <chrono>

/// The decoders VideoSettings' forceVideoDecoder can force. The values are persisted.
enum class VideoDecoderOption : int
{
    Default = 0,
    Software = 1,
    NVIDIA = 2,
    VAAPI = 3,
    DirectX3D = 4,
    VideoToolbox = 5,
    Intel = 6,
    Hardware = 8,
};

/// The option a stored forceVideoDecoder value names: the default for a value that names none, as 7 does, which
/// forced the Vulkan decoders.
constexpr VideoDecoderOption videoDecoderOptionFromSetting(int value)
{
    const bool valid = (value >= static_cast<int>(VideoDecoderOption::Default)) && (value <= static_cast<int>(VideoDecoderOption::Hardware)) && (value != 7);
    return valid ? static_cast<VideoDecoderOption>(value) : VideoDecoderOption::Default;
}

/// The most frames a software decoder is asked to decode at once: the range of VideoSettings' softwareDecoderThreads.
/// Each delays the picture.
inline constexpr int kMaxDecoderFrameThreads = 4;

/// How long decoding waits for a keyframe after frames were dropped: time for one that was asked for to arrive, and most
/// streams' own keyframe interval. A stream without keyframes (intra refresh), or one whose sender takes no requests,
/// would otherwise freeze for good, or for a whole GOP.
inline constexpr std::chrono::milliseconds kMaxKeyframeWait{2000};
