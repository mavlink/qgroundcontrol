#include "QGCVideoStreamInfo.h"

#include "QGCLoggingCategory.h"
#include "QGCMAVLink.h"

QGC_LOGGING_CATEGORY(QGCVideoStreamInfoLog, "Camera.QGCVideoStreamInfo")

QGCVideoStreamInfo::QGCVideoStreamInfo(const mavlink_video_stream_information_t& info, QObject* parent)
    : QObject(parent)
{
    qCDebug(QGCVideoStreamInfoLog) << this;

    (void) memcpy(&_streamInfo, &info, sizeof(mavlink_video_stream_information_t));
}

bool QGCVideoStreamInfo::isPlayable() const
{
    switch (_streamInfo.type) {
    case VIDEO_STREAM_TYPE_RTSP:
    case VIDEO_STREAM_TYPE_RTPUDP:
    case VIDEO_STREAM_TYPE_TCP_MPEG:
    case VIDEO_STREAM_TYPE_MPEG_TS:
    case VIDEO_STREAM_TYPE_SRT:
        return true;
    default:
        return false;
    }
}

QString QGCVideoStreamInfo::uri() const
{
    return QGCMAVLink::boundedStringField(_streamInfo.uri);
}

QString QGCVideoStreamInfo::name() const
{
    return QGCMAVLink::boundedStringField(_streamInfo.name);
}

qreal QGCVideoStreamInfo::aspectRatio() const
{
    qreal ar = 1.0;
    if (!resolution().isEmpty()) {
        ar = static_cast<double>(_streamInfo.resolution_h) / static_cast<double>(_streamInfo.resolution_v);
    }
    return ar;
}

bool QGCVideoStreamInfo::update(const mavlink_video_stream_information_t& info)
{
    // Equal bytes are equal fields. Fields that are equal with other bytes, as a string with a different rest behind
    // its terminator, count as a change, which every message was before the two were compared.
    // NOLINTNEXTLINE(bugprone-suspicious-memory-comparison)
    if (memcmp(&_streamInfo, &info, sizeof(mavlink_video_stream_information_t)) == 0) {
        return false;
    }
    (void) memcpy(&_streamInfo, &info, sizeof(mavlink_video_stream_information_t));
    emit infoChanged();
    return true;
}

bool QGCVideoStreamInfo::update(const mavlink_video_stream_status_t& status)
{
    bool changed = false;
    // mavlink_video_stream_information_t is packed, and GCC will not bind a reference to a packed field
    const auto updated = [&changed](auto current, auto value) {
        if (current != value) {
            changed = true;
        }
        return value;
    };

    _streamInfo.hfov = updated(_streamInfo.hfov, status.hfov);
    _streamInfo.flags = updated(_streamInfo.flags, status.flags);
    _streamInfo.bitrate = updated(_streamInfo.bitrate, status.bitrate);
    _streamInfo.rotation = updated(_streamInfo.rotation, status.rotation);
    _streamInfo.framerate = updated(_streamInfo.framerate, status.framerate);
    _streamInfo.resolution_h = updated(_streamInfo.resolution_h, status.resolution_h);
    _streamInfo.resolution_v = updated(_streamInfo.resolution_v, status.resolution_v);

    if (changed) {
        emit infoChanged();
    }

    return changed;
}
