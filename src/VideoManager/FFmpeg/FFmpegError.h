#pragma once

#include <QtCore/QString>

extern "C" {
#include <libavutil/error.h>
}

/// What FFmpeg says of its error @p code.
inline QString ffmpegErrorString(int code)
{
    char buffer[AV_ERROR_MAX_STRING_SIZE] = {};
    (void) av_strerror(code, buffer, sizeof(buffer));
    return QString::fromUtf8(buffer);
}
