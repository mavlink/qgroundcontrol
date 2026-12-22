#include "VideoRecordingListTest.h"

#include <QtCore/QDateTime>
#include <QtCore/QFile>
#include <QtCore/QRegularExpression>
#include <QtCore/QTemporaryDir>
#include <QtCore/QUrl>
#include <QtCore/QVariantMap>
#include <QtTest/QSignalSpy>

#include "VideoRecordingList.h"

namespace {

/// Creates the file @p path, last modified @p secondsAgo seconds ago.
bool createFile(const QString& path, int secondsAgo, const QByteArray& content = "data")
{
    QFile file(path);
    // Flushed first: writing later would set the time again.
    if (!file.open(QIODevice::WriteOnly) || (file.write(content) != content.size()) || !file.flush()) {
        return false;
    }
    return file.setFileTime(QDateTime::currentDateTime().addSecs(-secondsAgo), QFileDevice::FileModificationTime);
}

QStringList names(const QVariantList& recordings)
{
    QStringList result;
    for (const QVariant& recording : recordings) {
        result.append(recording.toMap().value(QStringLiteral("name")).toString());
    }
    return result;
}

}  // namespace

void VideoRecordingListTest::_testListsRecordingsNewestFirst()
{
    QVERIFY(createFile(tempFilePath(QStringLiteral("old.mp4")), 300));
    QVERIFY(createFile(tempFilePath(QStringLiteral("new.mkv")), 100, "longer data"));
    QVERIFY(createFile(tempFilePath(QStringLiteral("new.ass")), 100));
    QVERIFY(createFile(tempFilePath(QStringLiteral("middle.mov")), 200));
    QVERIFY(createFile(tempFilePath(QStringLiteral("notes.txt")), 0));

    VideoRecordingList list;
    QSignalSpy directorySpy(&list, &VideoRecordingList::directoryChanged);
    list.setDirectory(tempDirPath());
    QCOMPARE(directorySpy.count(), 1);
    QCOMPARE(names(list.recordings()), (QStringList{QStringLiteral("new.mkv"), QStringLiteral("middle.mov"), QStringLiteral("old.mp4")}));

    const QVariantMap newest = list.recordings().at(0).toMap();
    QCOMPARE(newest.value(QStringLiteral("path")).toString(), tempFilePath(QStringLiteral("new.mkv")));
    QCOMPARE(newest.value(QStringLiteral("url")).toUrl(), QUrl::fromLocalFile(tempFilePath(QStringLiteral("new.mkv"))));
    QCOMPARE(newest.value(QStringLiteral("size")).toLongLong(), 11);
    QCOMPARE(newest.value(QStringLiteral("subtitles")).toUrl(), QUrl::fromLocalFile(tempFilePath(QStringLiteral("new.ass"))));
    QVERIFY(list.recordings().at(1).toMap().value(QStringLiteral("subtitles")).toUrl().isEmpty());

    // A recording starting in the directory joins the list.
    QSignalSpy recordingsSpy(&list, &VideoRecordingList::recordingsChanged);
    QVERIFY(createFile(tempFilePath(QStringLiteral("latest.mp4")), 0));
    QVERIFY(recordingsSpy.wait(TestTimeout::mediumMs()));
    QCOMPARE(names(list.recordings()).first(), QStringLiteral("latest.mp4"));
}

void VideoRecordingListTest::_testRemove()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(createFile(dir.filePath(QStringLiteral("flight.mp4")), 100));
    QVERIFY(createFile(dir.filePath(QStringLiteral("flight.ass")), 100));
    QVERIFY(createFile(dir.filePath(QStringLiteral("other.mp4")), 200));

    VideoRecordingList list;
    list.setDirectory(dir.path());
    QCOMPARE(list.recordings().size(), 2);

    // Deletes the recording and its subtitles, and lists the rest at once.
    QVERIFY(list.remove(dir.filePath(QStringLiteral("flight.mp4"))));
    QVERIFY(!QFile::exists(dir.filePath(QStringLiteral("flight.mp4"))));
    QVERIFY(!QFile::exists(dir.filePath(QStringLiteral("flight.ass"))));
    QCOMPARE(names(list.recordings()), QStringList{QStringLiteral("other.mp4")});

    // Only recordings in its directory.
    QTemporaryDir elsewhere;
    QVERIFY(elsewhere.isValid());
    QVERIFY(createFile(elsewhere.filePath(QStringLiteral("keep.mp4")), 0));
    expectLogMessage("AnalyzeView.VideoRecordingList", QtWarningMsg, QRegularExpression(QStringLiteral("Not a recording")));
    QVERIFY(!list.remove(elsewhere.filePath(QStringLiteral("keep.mp4"))));
    verifyExpectedLogMessage();
    QVERIFY(QFile::exists(elsewhere.filePath(QStringLiteral("keep.mp4"))));

    expectLogMessage("AnalyzeView.VideoRecordingList", QtWarningMsg, QRegularExpression(QStringLiteral("Unable to delete")));
    QVERIFY(!list.remove(dir.filePath(QStringLiteral("gone.mp4"))));
    verifyExpectedLogMessage();
}

UT_REGISTER_TEST(VideoRecordingListTest)
