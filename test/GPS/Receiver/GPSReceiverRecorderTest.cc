#include "GPSReceiverRecorderTest.h"

#include <QtCore/QFile>
#include <QtCore/QRegularExpression>
#include <QtCore/QTemporaryDir>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

#include "GPSReceiverRecorder.h"
#include "ManualScheduler.h"
#include "Receiver/Support/GPSReceiverTestSupport.h"

using namespace GPSTest;

namespace {

QByteArray recorded(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

}  // namespace

void GPSReceiverRecorderTest::_recordsAcrossConnections()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    ManualScheduler scheduler;
    ScriptedGPSReceiver scripted(&scheduler);
    auto configuration = receiverConfiguration(kPassiveManufacturer);
    useTcp(configuration);
    scripted.receiver.setConfiguration(configuration);
    GPSReceiverRecorder* const recorder = scripted.receiver.recorder();

    // Nothing is recorded, or even reported, unless asked for.
    QVERIFY(scripted.receiver.connectReceiver());
    QVERIFY(!scripted.workers.current()->reportsData());
    scripted.workers.current()->data("before");
    QVERIFY(!recorder->active() && recorder->filePath().isEmpty());

    QVERIFY(recorder->start(directory.path()));
    const QString path = recorder->filePath();
    QVERIFY(path.startsWith(directory.path()));
    QVERIFY(scripted.workers.current()->reportsData());
    // Line endings and zeros are kept.
    const QByteArray first("$GP\r\n\xb5\x62\x00\n", 10);
    scripted.workers.current()->data(first);

    scripted.receiver.disconnectReceiver();
    QVERIFY(recorder->active());
    QVERIFY(scripted.receiver.connectReceiver());
    QVERIFY(scripted.workers.current()->reportsData());
    scripted.workers.current()->data("second");

    recorder->stop();
    QVERIFY(!scripted.workers.current()->reportsData());
    scripted.workers.current()->data("after");
    QCOMPARE(recorded(path), first + "second");
    QCOMPARE(recorder->filePath(), path);
    QVERIFY(recorder->problem().isEmpty());
}

void GPSReceiverRecorderTest::_stopsAtSizeLimit()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    GPSReceiverRecorder recorder(nullptr, 8);
    QSignalSpy changes(&recorder, &GPSReceiverRecorder::changed);
    QVERIFY(recorder.start(directory.path()));
    recorder.write("12345");
    QVERIFY(recorder.active());
    recorder.write("67890");
    QVERIFY(!recorder.active());
    QVERIFY(recorder.problem().contains(QStringLiteral("size limit")));
    recorder.write("more");
    QCOMPARE(recorded(recorder.filePath()), "1234567890");
    QCOMPARE(changes.size(), 2);
}

void GPSReceiverRecorderTest::_reportsUnusableDirectory()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    GPSReceiverRecorder recorder;
    expectLogMessage("GPS.Receiver.GPSReceiverRecorder", QtWarningMsg, QRegularExpression(QStringLiteral("Cannot open")));
    QVERIFY(!recorder.start(directory.filePath(QStringLiteral("missing"))));
    verifyExpectedLogMessage();
    QVERIFY(!recorder.active());
    QVERIFY(!recorder.problem().isEmpty());
    QVERIFY(recorder.start(directory.path()));
    QVERIFY(recorder.problem().isEmpty());
}

UT_REGISTER_TEST(GPSReceiverRecorderTest)
