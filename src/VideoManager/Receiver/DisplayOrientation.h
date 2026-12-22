#pragma once

#include <optional>

#include <QtCore/QByteArrayView>

/// How a picture is to be turned to be shown upright: mirrored left to right, then turned clockwise.
struct DisplayOrientation
{
    bool mirrored = false;
    /// 0 to 3.
    int clockwiseQuarters = 0;

    bool operator==(const DisplayOrientation&) const = default;
};

/// How an H.264 or H.265 stream's access units are laid out.
struct H26xLayout
{
    bool h265 = false;
    /// Bytes of the length in front of each NAL unit; 0 for a byte-stream, with start codes.
    int lengthSize = 0;

    /// The layout that goes with a decoder @p configuration record (avcC, hvcC); nullopt when it is cut short.
    static std::optional<H26xLayout> of(QByteArrayView configuration, bool h265);
};

/// Follows the orientation that a stream's display orientation SEI messages tell. A message holds until the next one,
/// or until a sequence starts without one.
class DisplayOrientationTracker
{
public:
    /// The orientation from the access unit @p unit on, the next of the stream; nullopt before the first message.
    std::optional<DisplayOrientation> follow(QByteArrayView unit, const H26xLayout& layout);

    std::optional<DisplayOrientation> current() const { return _current; }

private:
    std::optional<DisplayOrientation> _current;
};
