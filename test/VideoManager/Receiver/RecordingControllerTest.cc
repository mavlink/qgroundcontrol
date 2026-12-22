#include "RecordingControllerTest.h"

#include <chrono>

#include "QGCLoggingCategory.h"
#include "RecordingController.h"

QGC_LOGGING_CATEGORY(RecordingControllerTestLog, "Test.RecordingController")

namespace {

using FileFormat = VideoReceiver::FileFormat;

const QString kFile = QStringLiteral("/v/clip.mp4");
const QString kSecondFile = QStringLiteral("/v/clip_part2.mp4");

}  // namespace

void RecordingControllerTest::_testRecordsUntilEnded()
{
    RecordingController recording(RecordingControllerTestLog);
    QVERIFY(!recording.plan());
    QVERIFY(!recording.recordsTo(kFile));
    QVERIFY(!recording.end());

    recording.start(kFile, FileFormat::Mp4);
    QVERIFY(recording.plan());
    QCOMPARE(recording.plan()->format(), FileFormat::Mp4);
    QVERIFY(recording.recordsTo(kFile));

    QVERIFY(recording.end());
    QVERIFY(!recording.plan());
    // Reports of the recorder that arrive after the end.
    recording.onFileOpened(kFile);
    recording.onFileClosed(kFile);
    recording.onSessionEnded();
    QVERIFY(!recording.continueWhenPartDue());
    QVERIFY(!recording.onNeedsNewFile(kFile));
    QVERIFY(!recording.onNeedsFormat(kFile, FileFormat::Mkv));
    QVERIFY(!recording.plan());
}

void RecordingControllerTest::_testMovesOnToNextPart()
{
    // A part is due as soon as it got a frame.
    RecordingController recording(RecordingControllerTestLog, std::chrono::milliseconds(0));
    recording.start(kFile, FileFormat::Mp4);
    QVERIFY(!recording.continueWhenPartDue());
    // Nothing was recorded: the next session records to the same file.
    recording.onSessionEnded();
    QVERIFY(recording.recordsTo(kFile));

    recording.onFileOpened(kFile);
    QVERIFY(recording.continueWhenPartDue());
    QVERIFY(recording.recordsTo(kSecondFile));
    QVERIFY(!recording.continueWhenPartDue());

    recording.onFileOpened(kSecondFile);
    recording.onSessionEnded();
    QVERIFY(recording.recordsTo(QStringLiteral("/v/clip_part3.mp4")));

    // A part takes an hour unless told otherwise.
    RecordingController hourly(RecordingControllerTestLog);
    hourly.start(kFile, FileFormat::Mp4);
    hourly.onFileOpened(kFile);
    QVERIFY(!hourly.continueWhenPartDue());
}

void RecordingControllerTest::_testFollowsRecorderReports()
{
    RecordingController recording(RecordingControllerTestLog);
    recording.start(kFile, FileFormat::Mp4);
    recording.onFileOpened(kFile);
    QVERIFY(recording.plan()->opened());

    QVERIFY(recording.onNeedsNewFile(kFile));
    QVERIFY(recording.recordsTo(kSecondFile));

    QVERIFY(recording.onNeedsFormat(kSecondFile, FileFormat::Mkv));
    QCOMPARE(recording.plan()->format(), FileFormat::Mkv);
    QVERIFY(recording.recordsTo(QStringLiteral("/v/clip_part2.mkv")));
}

void RecordingControllerTest::_testIgnoresReportsOnOtherFiles()
{
    RecordingController recording(RecordingControllerTestLog);
    recording.start(kFile, FileFormat::Mp4);
    recording.onFileOpened(kSecondFile);
    QVERIFY(!recording.plan()->opened());

    recording.onFileOpened(kFile);
    QVERIFY(!recording.onNeedsNewFile(kSecondFile));
    QVERIFY(!recording.onNeedsFormat(kSecondFile, FileFormat::Mkv));
    QVERIFY(recording.recordsTo(kFile));
    QCOMPARE(recording.plan()->format(), FileFormat::Mp4);
}

UT_REGISTER_TEST(RecordingControllerTest, TestLabel::Unit)
