#pragma once

#include <chrono>
#include <optional>

/// Notices that a hardware decoder, which opened, gives no pictures: some drivers fail on a stream only as they decode
/// it, and Android can take a decoder from the application. A new one starts with each decoder.
///
/// A decoder owes a picture once it got a keyframe. Damaged packets, which bring none either, and the pictures a decoder
/// may keep back to order them are allowed for: it has failed after kMaxSilence only with kMinPackets offered in vain, or
/// kMinErrors of its own.
class FFmpegHardwareDecoderCheck
{
public:
    using TimePoint = std::chrono::steady_clock::time_point;

    static constexpr std::chrono::milliseconds kMaxSilence{1000};
    /// More than the 16 pictures that H.264 and H.265 let a decoder keep back.
    static constexpr int kMinPackets = 20;
    static constexpr int kMinErrors = 3;
    static constexpr int kWorkingPictures = 100;

    /// A packet is offered to the decoder. Before what comes of it.
    void notePacket(TimePoint now, bool keyframe);
    /// The decoder failed, other than over a packet's data.
    void noteError();
    void notePicture();

    bool failed(TimePoint now) const;

    /// The decoder can decode the stream: one that fails later may do so again once it is opened anew.
    bool worked() const { return _pictures >= kWorkingPictures; }

private:
    /// When it got the first keyframe since the last picture.
    std::optional<TimePoint> _keyframeTime;
    int _packets = 0;
    int _errors = 0;
    int _pictures = 0;
};
