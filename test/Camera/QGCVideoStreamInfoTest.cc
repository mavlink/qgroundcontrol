#include "QGCVideoStreamInfoTest.h"

#include <QtTest/QSignalSpy>

#include "QGCVideoStreamInfo.h"

namespace {

mavlink_video_stream_information_t _makeVideoStreamInfo()
{
    mavlink_video_stream_information_t info{};
    info.stream_id = 3;
    info.type = VIDEO_STREAM_TYPE_RTSP;
    info.flags = VIDEO_STREAM_STATUS_FLAGS_RUNNING;
    info.encoding = VIDEO_STREAM_ENCODING_H264;
    info.resolution_h = 1920;
    info.resolution_v = 1080;
    info.framerate = 30.0f;
    info.bitrate = 8000000;
    info.rotation = 0;
    info.hfov = 90;
    qstrncpy(info.name, "Main Stream", sizeof(info.name));
    qstrncpy(info.uri, "rtsp://127.0.0.1/main", sizeof(info.uri));
    return info;
}

mavlink_video_stream_status_t _makeVideoStreamStatusFromInfo(const mavlink_video_stream_information_t& info)
{
    mavlink_video_stream_status_t status{};
    status.stream_id = info.stream_id;
    status.flags = info.flags;
    status.framerate = info.framerate;
    status.resolution_h = info.resolution_h;
    status.resolution_v = info.resolution_v;
    status.bitrate = info.bitrate;
    status.rotation = info.rotation;
    status.hfov = info.hfov;
    return status;
}

}  // namespace

void QGCVideoStreamInfoTest::_aspectRatioFromResolution_test()
{
    const mavlink_video_stream_information_t info = _makeVideoStreamInfo();
    QGCVideoStreamInfo streamInfo(info);

    QCOMPARE(streamInfo.aspectRatio(), static_cast<qreal>(1920.0 / 1080.0));
}

void QGCVideoStreamInfoTest::_aspectRatioDefaultsToOneWithoutResolution_test_data()
{
    QTest::addColumn<int>("width");
    QTest::addColumn<int>("height");

    QTest::newRow("none") << 0 << 0;
    QTest::newRow("no width") << 0 << 1080;
    QTest::newRow("no height") << 1920 << 0;
}

void QGCVideoStreamInfoTest::_aspectRatioDefaultsToOneWithoutResolution_test()
{
    QFETCH(int, width);
    QFETCH(int, height);

    mavlink_video_stream_information_t info = _makeVideoStreamInfo();
    info.resolution_h = static_cast<uint16_t>(width);
    info.resolution_v = static_cast<uint16_t>(height);

    QGCVideoStreamInfo streamInfo(info);
    QCOMPARE(streamInfo.aspectRatio(), 1.0);
}

void QGCVideoStreamInfoTest::_stringsStopAtFieldBoundary_test()
{
    // MAVLink sends no terminator with a string that fills its field.
    mavlink_video_stream_information_t info = _makeVideoStreamInfo();
    const QByteArray name(sizeof(info.name), 'n');
    const QByteArray uri(sizeof(info.uri), 'u');
    (void) memcpy(info.name, name.constData(), sizeof(info.name));
    (void) memcpy(info.uri, uri.constData(), sizeof(info.uri));

    const QGCVideoStreamInfo streamInfo(info);
    QCOMPARE(streamInfo.name(), QString::fromLatin1(name));
    QCOMPARE(streamInfo.uri(), QString::fromLatin1(uri));
}

void QGCVideoStreamInfoTest::_updateFromAnnouncement_test()
{
    mavlink_video_stream_information_t info = _makeVideoStreamInfo();
    QGCVideoStreamInfo streamInfo(info);
    QSignalSpy spy(&streamInfo, &QGCVideoStreamInfo::infoChanged);

    // The same announcement again changes nothing.
    QVERIFY(!streamInfo.update(info));
    QCOMPARE(spy.count(), 0);

    qstrncpy(info.uri, "rtsp://127.0.0.1/moved", sizeof(info.uri));
    info.encoding = VIDEO_STREAM_ENCODING_H265;
    QVERIFY(streamInfo.update(info));
    QCOMPARE(spy.count(), 1);
    QCOMPARE(streamInfo.uri(), QStringLiteral("rtsp://127.0.0.1/moved"));
    QCOMPARE(streamInfo.encoding(), static_cast<quint8>(VIDEO_STREAM_ENCODING_H265));
}

void QGCVideoStreamInfoTest::_updateNoChange_test()
{
    const mavlink_video_stream_information_t info = _makeVideoStreamInfo();
    QGCVideoStreamInfo streamInfo(info);

    QSignalSpy spy(&streamInfo, &QGCVideoStreamInfo::infoChanged);
    QVERIFY(spy.isValid());

    const bool changed = streamInfo.update(_makeVideoStreamStatusFromInfo(info));
    QVERIFY(!changed);
    QCOMPARE(spy.count(), 0);
}

void QGCVideoStreamInfoTest::_updateChangedFieldsEmitsSignal_test()
{
    const mavlink_video_stream_information_t info = _makeVideoStreamInfo();
    QGCVideoStreamInfo streamInfo(info);

    QSignalSpy spy(&streamInfo, &QGCVideoStreamInfo::infoChanged);
    QVERIFY(spy.isValid());

    mavlink_video_stream_status_t updated = _makeVideoStreamStatusFromInfo(info);
    updated.flags = VIDEO_STREAM_STATUS_FLAGS_RUNNING | VIDEO_STREAM_STATUS_FLAGS_THERMAL;
    updated.hfov = 110;
    updated.rotation = 270;
    updated.bitrate = 5000000;
    updated.framerate = 24.0f;
    updated.resolution_h = 1280;
    updated.resolution_v = 720;

    const bool changed = streamInfo.update(updated);
    QVERIFY(changed);
    QCOMPARE(spy.count(), 1);
    QCOMPARE(streamInfo.hfov(), 110);
    QCOMPARE(streamInfo.rotation(), 270);
    QCOMPARE(streamInfo.bitrate(), 5000000U);
    QCOMPARE(streamInfo.resolution(), QSize(1280, 720));
    QCOMPARE(streamInfo.framerate(), 24.0);
    QVERIFY(streamInfo.isActive());
    QVERIFY(streamInfo.isThermal());
}

UT_REGISTER_TEST(QGCVideoStreamInfoTest, TestLabel::Unit)
