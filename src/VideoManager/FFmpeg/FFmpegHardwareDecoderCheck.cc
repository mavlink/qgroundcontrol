#include "FFmpegHardwareDecoderCheck.h"

void FFmpegHardwareDecoderCheck::notePacket(TimePoint now, bool keyframe)
{
    if (!_keyframeTime && keyframe) {
        _keyframeTime = now;
    }
    if (_keyframeTime) {
        ++_packets;
    }
}

void FFmpegHardwareDecoderCheck::noteError()
{
    if (_keyframeTime) {
        ++_errors;
    }
}

void FFmpegHardwareDecoderCheck::notePicture()
{
    _keyframeTime.reset();
    _packets = 0;
    _errors = 0;
    if (!worked()) {
        ++_pictures;
    }
}

bool FFmpegHardwareDecoderCheck::failed(TimePoint now) const
{
    return _keyframeTime && ((now - *_keyframeTime) >= kMaxSilence) && ((_packets >= kMinPackets) || (_errors >= kMinErrors));
}
