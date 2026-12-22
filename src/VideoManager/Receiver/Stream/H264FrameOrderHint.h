#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QByteArrayView>

/// Tells a decoder that the frames of an H.264 byte-stream come in the order they are shown in, where the stream leaves
/// that open: a decoder may then hold back as many frames as could be out of order, as those of Android and macOS do.
///
/// Adds the VUI's bitstream restriction to the sequence parameter set (ITU-T H.264, annex E), with no frames to reorder.
/// Where the stream has one that says so itself, only its number of frame buffers is changed, and one with frames to
/// reorder is left alone. So is H.265, whose parameter sets always tell.
class H264FrameOrderHint
{
public:
    /// The frame buffers to tell of (max_dec_frame_buffering), by when the decoder gives out a frame.
    enum class FrameBuffers
    {
        Fewest,    ///< As many as there are reference frames: once every buffer is taken, as Android's and macOS's decoders
        OneSpare,  ///< One more: only while a buffer is free, as GStreamer's stateless decoders (va, d3d11, nv)
    };

    explicit H264FrameOrderHint(FrameBuffers buffers)
        : _buffers(buffers)
    {}

    /// The access unit @p unit, the next of the stream, with the hint; null when it goes as it is. After a B slice, which
    /// only a stream that reorders its frames has, all do: its next parameter set takes the hint back.
    QByteArray follow(QByteArrayView unit);

    /// The parameter sets in @p unit with the hint; null when none takes it.
    static QByteArray give(QByteArrayView unit, FrameBuffers buffers);

private:
    const FrameBuffers _buffers;
    bool _reordered = false;
};
