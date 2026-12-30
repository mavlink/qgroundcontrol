#include "TileServerPausesTest.h"

#include <functional>

#include <QtCore/QRegularExpression>

#include "Fixtures/CannedNetwork.h"
#include "ManualScheduler.h"
#include "TileServerPauses.h"

namespace {

using std::chrono::seconds;

const QString kPausedMapType = QStringLiteral("Bing Road");
const QString kMapTypeOfSameServer = QStringLiteral("Bing Hybrid");

/// Tells \a pauses of an answer with \a httpStatus, which is an error from 400 on
bool tellOfAnswer(TileServerPauses& pauses, int httpStatus, const QByteArray& retryAfter = QByteArray())
{
    CannedAnswer answer;
    answer.error = (httpStatus >= 400) ? QNetworkReply::UnknownContentError : QNetworkReply::NoError;
    answer.httpStatus = httpStatus;
    answer.retryAfter = retryAfter;
    CannedNetworkReply reply(QNetworkRequest(), answer, nullptr, true /* hold */);
    reply.finishNormally();
    return pauses.replyFinished(kPausedMapType, &reply);
}

}  // namespace

void TileServerPausesTest::_testPauseLength_data()
{
    QTest::addColumn<int>("httpStatus");
    QTest::addColumn<QByteArray>("retryAfter");
    QTest::addColumn<int>("pauseSeconds");  // 0: no pause

    QTest::newRow("asked too often") << 429 << QByteArray() << 30;
    QTest::newRow("asked too often, with a time") << 429 << QByteArrayLiteral("5") << 5;
    QTest::newRow("asked too often, with no time to wait") << 429 << QByteArrayLiteral("0") << 1;
    QTest::newRow("asked too often, with too long a time") << 429 << QByteArrayLiteral("99999") << 600;
    QTest::newRow("asked too often, with a date that is past") << 429 << QByteArrayLiteral("Wed, 21 Oct 2015 07:28:00 GMT") << 1;
    QTest::newRow("unavailable, with a time") << 503 << QByteArrayLiteral("7") << 7;
    // It may well answer the next request
    QTest::newRow("unavailable") << 503 << QByteArray() << 0;
    QTest::newRow("another error") << 500 << QByteArrayLiteral("7") << 0;
    QTest::newRow("a tile") << 200 << QByteArray() << 0;
}

void TileServerPausesTest::_testPauseLength()
{
    QFETCH(int, httpStatus);
    QFETCH(QByteArray, retryAfter);
    QFETCH(int, pauseSeconds);

    ManualScheduler scheduler;
    TileServerPauses pauses(&scheduler);
    const bool pauseExpected = pauseSeconds > 0;
    if (pauseExpected) {
        expectLogMessage("MapTiles.TileServerPauses", QtWarningMsg, QRegularExpression(QStringLiteral("asked to wait")));
    }
    QCOMPARE(tellOfAnswer(pauses, httpStatus, retryAfter), pauseExpected);
    if (pauseExpected) {
        verifyExpectedLogMessage();
    }

    QCOMPARE(pauses.paused(kPausedMapType), pauseExpected);
    QCOMPARE(pauses.paused(kMapTypeOfSameServer), pauseExpected);
    QVERIFY(!pauses.paused(QStringLiteral("Google Satellite")));
    if (pauseExpected) {
        QVERIFY(scheduler.advanceBy(seconds{pauseSeconds} - std::chrono::milliseconds{1}));
        QVERIFY(pauses.paused(kPausedMapType));
        QVERIFY(scheduler.advanceBy(std::chrono::milliseconds{1}));
        QVERIFY(!pauses.paused(kPausedMapType));
    }
}

void TileServerPausesTest::_testHeldRequestsTakeTurns()
{
    ManualScheduler scheduler;
    TileServerPauses pauses(&scheduler);
    QStringList asked;
    const auto ask = [&asked](const QString& name, bool stillWanted = true) {
        return [&asked, name, stillWanted]() {
            if (stillWanted) {
                asked.append(name);
            }
            return stillWanted;
        };
    };
    QVERIFY(!pauses.hold(kPausedMapType, this, ask(QStringLiteral("before any pause"))));

    expectLogMessage("MapTiles.TileServerPauses", QtWarningMsg, QRegularExpression(QStringLiteral("asked to wait")));
    QVERIFY(tellOfAnswer(pauses, 429, QByteArrayLiteral("5")));
    verifyExpectedLogMessage();
    // To a request made before the pause: no refusal of its own, which would warn again
    QVERIFY(tellOfAnswer(pauses, 429, QByteArrayLiteral("3")));

    QVERIFY(pauses.hold(kPausedMapType, this, ask(QStringLiteral("first"))));
    QVERIFY(pauses.hold(kPausedMapType, this, ask(QStringLiteral("no longer wanted"), false)));
    {
        QObject gone;
        QVERIFY(pauses.hold(kPausedMapType, &gone, ask(QStringLiteral("of an object that is gone"))));
    }
    QVERIFY(pauses.hold(kMapTypeOfSameServer, this, ask(QStringLiteral("second"))));
    QVERIFY(asked.isEmpty());

    QVERIFY(scheduler.advanceBy(seconds{5}));
    QCOMPARE(asked, QStringList{QStringLiteral("first")});
    // Made while others wait for their turn, it goes after them
    QVERIFY(pauses.hold(kPausedMapType, this, ask(QStringLiteral("third"))));
    QVERIFY(scheduler.advanceBy(TileServerPauses::kReleaseInterval));
    QCOMPARE(asked, (QStringList{QStringLiteral("first"), QStringLiteral("second")}));
    QVERIFY(scheduler.advanceBy(TileServerPauses::kReleaseInterval));
    QCOMPARE(asked.last(), QStringLiteral("third"));

    QVERIFY(scheduler.advanceBy(TileServerPauses::kReleaseInterval));
    QVERIFY(!pauses.hold(kPausedMapType, this, ask(QStringLiteral("after all"))));
}

void TileServerPausesTest::_testRepeatedRefusalsLengthenThePause()
{
    ManualScheduler scheduler;
    TileServerPauses pauses(&scheduler);
    const auto pauseSeconds = [&]() {
        int length = 0;
        while (pauses.paused(kPausedMapType) && scheduler.advanceBy(seconds{1})) {
            length++;
        }
        return length;
    };

    for (const int expected : {10, 20, 40}) {
        expectLogMessage("MapTiles.TileServerPauses", QtWarningMsg, QRegularExpression(QStringLiteral("asked to wait")));
        QVERIFY(tellOfAnswer(pauses, 429, QByteArrayLiteral("10")));
        verifyExpectedLogMessage();
        QCOMPARE(pauseSeconds(), expected);
    }

    QVERIFY(!tellOfAnswer(pauses, 200));
    expectLogMessage("MapTiles.TileServerPauses", QtWarningMsg, QRegularExpression(QStringLiteral("asked to wait")));
    QVERIFY(tellOfAnswer(pauses, 429, QByteArrayLiteral("10")));
    verifyExpectedLogMessage();
    QCOMPARE(pauseSeconds(), 10);
}

void TileServerPausesTest::_testServerIsAskedAsUsualAfterEnoughTurns()
{
    ManualScheduler scheduler;
    TileServerPauses pauses(&scheduler);
    expectLogMessage("MapTiles.TileServerPauses", QtWarningMsg, QRegularExpression(QStringLiteral("asked to wait")));
    QVERIFY(tellOfAnswer(pauses, 429, QByteArrayLiteral("1")));
    verifyExpectedLogMessage();

    // As an offline download, which has a next tile to ask for after each one
    int asked = 0;
    std::function<bool()> askAndWaitAgain;
    askAndWaitAgain = [&]() {
        asked++;
        (void) pauses.hold(kPausedMapType, this, askAndWaitAgain);
        return true;
    };
    QVERIFY(pauses.hold(kPausedMapType, this, askAndWaitAgain));

    QVERIFY(scheduler.advanceBy(seconds{1} + (TileServerPauses::kReleaseInterval * (TileServerPauses::kReleaseTurns - 1))));
    QCOMPARE(asked, TileServerPauses::kReleaseTurns);
    QVERIFY(scheduler.advanceBy(TileServerPauses::kReleaseInterval));
    QCOMPARE(asked, TileServerPauses::kReleaseTurns + 1);
    QVERIFY(!pauses.hold(kPausedMapType, this, askAndWaitAgain));
}

UT_REGISTER_TEST(TileServerPausesTest)
