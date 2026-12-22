#pragma once

#include <QtMultimedia/qtvideo.h>

/// How a video's picture is shown, against how it is coded: turned clockwise, then mirrored left to right, in the order
/// of QVideoFrame and VideoOutput. DisplayOrientation, which a stream's messages tell, mirrors first.
struct PictureOrientation
{
    QtVideo::Rotation rotation = QtVideo::Rotation::None;
    bool mirrored = false;

    friend bool operator==(const PictureOrientation&, const PictureOrientation&) = default;
};
