#pragma once

#include <chrono>

#include <QtCore/QList>
#include <QtCore/QRegularExpression>
#include <QtCore/QString>

#include "QtMultimediaVideoReceiver.h"
#include "QtMultimediaVideoReceiverTest.h"
#include "VideoTestHelpers.h"

/// What the tests that run a QtMultimediaVideoReceiver share, and the log lines every test of a QtVideoRecorder lets
/// pass.
namespace QtMultimediaTest {

/// A log line a test lets pass: the arguments of UnitTest::ignoreLogMessage(), which only a test class can call.
struct IgnoredLog
{
    const char* category;
    QtMsgType type;
    QRegularExpression pattern;
};

/// Qt's FFmpeg player warns that a live stream can't loop, though nothing asked it to, and tells when the machine has
/// no hardware decoder for the stream.
inline QList<IgnoredLog> playerLogs()
{
    return {
        {"default", QtWarningMsg, QRegularExpression(QStringLiteral("^Cannot set loops for non-seekable source$"))},
        {"qt.multimedia.playbackengine.codec", QtInfoMsg, QRegularExpression(QStringLiteral("No HW decoder found"))},
    };
}

/// Qt reports each format this platform can't encode, which the recorder moves past.
inline QList<IgnoredLog> encoderFallbackLogs()
{
    return {
        {"qt.multimedia.ffmpeg.encoder", QtInfoMsg, QRegularExpression(QStringLiteral("^Recording new media"))},
        {"default", QtWarningMsg, QRegularExpression(QStringLiteral("^Could not find target format"))},
        {"qt.multimedia.ffmpeg.videoencoder", QtWarningMsg, QRegularExpression(QStringLiteral("^(No valid video codecs found|Couldn't open video encoder)"))},
        {"Video.QtVideoRecorder", QtWarningMsg, QRegularExpression(QStringLiteral("^Recording error: .* \"Could not initialize encoder\"$"))},
    };
}

/// A QtMultimediaVideoReceiver playing @p uri into a VideoOutput, sampled often.
struct ReceiverUnderTest : VideoTestHelpers::PlayingReceiver<QtMultimediaVideoReceiver>
{
    explicit ReceiverUnderTest(const QString& uri, bool autoReconnect = false, std::chrono::seconds timeout = std::chrono::seconds(2))
        : PlayingReceiver(uri, autoReconnect, timeout)
    {
        QtMultimediaVideoReceiverTest::sampleOften(*receiver);
    }
};

}  // namespace QtMultimediaTest
