#include "QGCFileWriterTest.h"

#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QSemaphore>

#include "QGCFileWriter.h"

void QGCFileWriterTest::_testFlushWaitsForEverythingQueued()
{
    const QString path = tempFilePath("writer.log");
    QGCFileWriter writer;
    writer.setFilePath(path);

    // A batch written before the first flush must not count as that flush.
    writer.write("first\n");
    QTRY_VERIFY_WITH_TIMEOUT(writer.fileSize() > 0, TestTimeout::mediumMs());

    QSemaphore formatting;
    writer.writeDeferred([&formatting]() {
        formatting.acquire();
        return QByteArray("second\n");
    });
    writer.write("third\n");
    const bool flushedEarly = writer.flush(0);
    formatting.release();
    QVERIFY(!flushedEarly);

    QVERIFY(writer.flush());
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly | QIODevice::Text));
    QCOMPARE(file.readAll(), QByteArray("first\nsecond\nthird\n"));
}

void QGCFileWriterTest::_testFlushEndsWhenTheFileCannotBeOpened()
{
    constexpr int kFlushTimeoutMs = 20000;
    QGCFileWriter writer;
    writer.setFilePath(tempFilePath("missing/writer.log"));
    writer.write("lost\n");

    QElapsedTimer timer;
    timer.start();
    QVERIFY(!writer.flush(kFlushTimeoutMs));
    QVERIFY(timer.elapsed() < kFlushTimeoutMs);
    QVERIFY(writer.hasError());
}

UT_REGISTER_TEST_LIGHTWEIGHT(QGCFileWriterTest)
