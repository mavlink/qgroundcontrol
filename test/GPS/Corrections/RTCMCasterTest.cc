#include "RTCMCasterTest.h"

#include <memory>

#include <QtCore/QDateTime>
#include <QtCore/QRegularExpression>
#include <QtNetwork/QTcpSocket>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

#include "ManualScheduler.h"
#include "NTRIPConnectionConfig.h"
#include "NTRIPHttpCodec.h"
#include "NTRIPSourceTable.h"
#include "Protocols/Support/ProtocolTestPackets.h"
#include "RTCMCaster.h"
#include "Transport/Support/UnreachableProxy.h"

namespace {

const QString PASSWORD = QStringLiteral("s3cret:pass");

QByteArray casterRequest(const QByteArray& mountpoint, bool version2, const QString& password = PASSWORD)
{
    QByteArray request = "GET /" + mountpoint + (version2 ? " HTTP/1.1\r\nHost: caster\r\nntrip-version: Ntrip/2.0\r\n" : " HTTP/1.0\r\n");
    if (!password.isNull()) {
        request += "Authorization: Basic " + QStringLiteral("anyone:%1").arg(password).toUtf8().toBase64() + "\r\n";
    }
    return request + "User-Agent: NTRIP Rover/1.0\r\n\r\n";
}

std::unique_ptr<QTcpSocket> connectTo(const RTCMCaster& caster, const QByteArray& request = {}, const QString& host = QStringLiteral("127.0.0.1"))
{
    auto client = std::make_unique<QTcpSocket>();
    client->setProxy(QNetworkProxy::NoProxy);
    client->connectToHost(QHostAddress(host), caster.port());
    if (!client->waitForConnected(TestTimeout::mediumMs())) {
        return nullptr;
    }
    client->write(request);
    return client;
}

bool waitForClosed(const QTcpSocket& client)
{
    return QTest::qWaitFor([&client]() { return client.state() == QAbstractSocket::UnconnectedState; }, TestTimeout::mediumMs());
}

}  // namespace

void RTCMCasterTest::_answersRequests_data()
{
    QTest::addColumn<QByteArray>("request");
    QTest::addColumn<bool>("sourceTable");
    QTest::addColumn<bool>("streams");
    QTest::addColumn<NTRIPError>("error");
    QTest::addColumn<QString>("host");
    const QString localhost = QStringLiteral("127.0.0.1");
    const auto stream = [&localhost](const char* name, const QByteArray& request, std::optional<NTRIPError> error = {}) {
        QTest::newRow(name) << request << false << !error << error.value_or(NTRIPError::Unknown) << localhost;
    };
    NTRIPConnectionConfig ownConnection;
    ownConnection.host = QStringLiteral("localhost");
    ownConnection.username = QStringLiteral("user");
    ownConnection.password = PASSWORD;
    ownConnection.mountpoint = QStringLiteral("QGC");
    const QByteArray own = NTRIPHttpRequest::build(ownConnection, NTRIPHttpPurpose::Corrections, NTRIPVersion::Version2).bytes;
    stream("version-1", casterRequest("QGC", false));
    stream("version-2", casterRequest("QGC", true));
    stream("wrong-password", casterRequest("QGC", true, QStringLiteral("s3cret")), NTRIPError::AuthFailed);
    stream("no-password", casterRequest("QGC", false, QString()), NTRIPError::AuthFailed);
    stream("unknown-mountpoint-1", casterRequest("OTHER", false), NTRIPError::InvalidMountpoint);
    stream("unknown-mountpoint-2", casterRequest("OTHER", true), NTRIPError::InvalidMountpoint);
    stream("not-a-request", "SOURCE pass /QGC\r\n\r\n", NTRIPError::RequestRejected);
    stream("too-long", QByteArray(RTCMCaster::MAX_REQUEST_BYTES, 'x'), NTRIPError::RequestRejected);
    stream("own-client", own, NTRIPError::RequestRejected);
#ifdef Q_OS_LINUX
    // Debian names the computer itself 127.0.1.1, and the client's end is still 127.0.0.1.
    QTest::newRow("own-client-by-host-name") << own << false << false << NTRIPError::RequestRejected << QStringLiteral("127.0.1.1");
#endif
    QTest::newRow("source-table-1") << casterRequest({}, false, QString()) << true << false << NTRIPError::Unknown << localhost;
    QTest::newRow("source-table-2") << casterRequest({}, true, QString()) << true << false << NTRIPError::Unknown << localhost;
}

void RTCMCasterTest::_answersRequests()
{
    QFETCH(QByteArray, request);
    QFETCH(bool, sourceTable);
    QFETCH(bool, streams);
    QFETCH(NTRIPError, error);
    QFETCH(QString, host);
    QVERIFY(!request.isEmpty());

    RTCMCaster caster;
    QVERIFY(caster.start(0, PASSWORD));
    const auto client = connectTo(caster, request, host);
    QVERIFY(client);
    const QByteArray frame = GPSTest::rtcmMessage(1077, 30);
    if (streams) {
        QTRY_COMPARE_WITH_TIMEOUT(caster.clientCount(), 1, TestTimeout::mediumMs());
        caster.send(frame);
        QTRY_VERIFY_WITH_TIMEOUT(client->peek(client->bytesAvailable()).endsWith(frame), TestTimeout::mediumMs());
        caster.stop();
    }
    QVERIFY(waitForClosed(*client));
    QCOMPARE(caster.clientCount(), 0);

    // QGC's own client understands every answer.
    NTRIPHttpDecoder decoder(sourceTable ? NTRIPHttpPurpose::SourceTable : NTRIPHttpPurpose::Corrections);
    const auto result = decoder.feed(client->readAll(), QDateTime::currentDateTimeUtc());
    if (sourceTable) {
        QVERIFY(result.connected);
        QVERIFY(ntripSourceTableComplete(result.body));
        const auto mountpoint = NTRIPMountpoint::fromSourceTableLine(QString::fromUtf8(result.body.split('\n').first()));
        QVERIFY(mountpoint);
        QCOMPARE(mountpoint->mountpoint, QStringLiteral("QGC"));
        QCOMPARE(mountpoint->authentication, NTRIPMountpoint::Authentication::Basic);
        QVERIFY(!mountpoint->needsPosition);
    } else if (streams) {
        QVERIFY(result.connected);
        QCOMPARE(result.body, frame);
    } else {
        const auto failure = result.failure ? result.failure : decoder.finish().failure;
        QVERIFY(failure);
        QCOMPARE(failure->code, error);
    }
}

void RTCMCasterTest::_streamsToEveryClient()
{
    const GPSTest::UnreachableProxy proxy;
    RTCMCaster caster;
    QSignalSpy changes(&caster, &RTCMCaster::clientCountChanged);
    QVERIFY(caster.start(0, PASSWORD));
    const auto first = connectTo(caster, casterRequest("QGC", false));
    // A request may arrive in parts.
    const QByteArray request = casterRequest("QGC", false);
    const auto second = connectTo(caster, request.first(20));
    QVERIFY(first && second);
    QTRY_COMPARE_WITH_TIMEOUT(caster.clientCount(), 1, TestTimeout::mediumMs());
    second->write(request.sliced(20));
    QTRY_COMPARE_WITH_TIMEOUT(caster.clientCount(), 2, TestTimeout::mediumMs());
    QCOMPARE(changes.size(), 2);

    // Position reports do not disturb the stream.
    first->write("$GPGGA,,,,,,0,,,,,,,,*66\r\n");
    const QByteArray frames[] = {GPSTest::rtcmMessage(1005, 20), GPSTest::rtcmMessage(1077, 200)};
    for (const QByteArray& frame : frames) {
        caster.send(frame);
    }
    const QByteArray expected = "ICY 200 OK\r\n\r\n" + frames[0] + frames[1];
    for (QTcpSocket* const client : {first.get(), second.get()}) {
        QTRY_COMPARE_WITH_TIMEOUT(client->bytesAvailable(), expected.size(), TestTimeout::mediumMs());
        QCOMPARE(client->readAll(), expected);
    }

    second->disconnectFromHost();
    QTRY_COMPARE_WITH_TIMEOUT(caster.clientCount(), 1, TestTimeout::mediumMs());
    caster.stop();
    QVERIFY(waitForClosed(*first));
    QCOMPARE(changes.size(), 4);
    QCOMPARE(caster.port(), 0);
}

void RTCMCasterTest::_dropsUnresponsiveClients()
{
    ManualScheduler scheduler;
    RTCMCaster caster(nullptr, &scheduler);
    QVERIFY(caster.start(0, PASSWORD));
    const auto streaming = connectTo(caster, casterRequest("QGC", false));
    const auto silent = connectTo(caster, "GET /QGC HTTP/1.0\r\n");
    QVERIFY(streaming && silent);
    QTRY_COMPARE_WITH_TIMEOUT(caster.clientCount(), 1, TestTimeout::mediumMs());
    QTRY_COMPARE_WITH_TIMEOUT(caster.findChildren<QTcpSocket*>().size(), 2, TestTimeout::mediumMs());

    QVERIFY(scheduler.advanceBy(RTCMCaster::REQUEST_TIMEOUT));
    QVERIFY(waitForClosed(*silent));
    QCOMPARE(caster.clientCount(), 1);

    // Without the event loop nothing is sent, as with a client that does not read.
    expectLogMessage("GPS.Corrections.RTCMCaster", QtWarningMsg, QRegularExpression(QStringLiteral("too slow")));
    const QByteArray frame = GPSTest::rtcmMessage(1077, 1000);
    for (qint64 sent = 0; sent <= RTCMCaster::MAX_PENDING_BYTES; sent += frame.size()) {
        QCOMPARE(caster.clientCount(), 1);
        caster.send(frame);
    }
    verifyExpectedLogMessage();
    QCOMPARE(caster.clientCount(), 0);
}

void RTCMCasterTest::_limitsClients()
{
    RTCMCaster caster;
    QVERIFY(caster.start(0, PASSWORD));
    std::vector<std::unique_ptr<QTcpSocket>> clients;
    for (int i = 0; i < RTCMCaster::MAX_CLIENTS; ++i) {
        clients.push_back(connectTo(caster, casterRequest("QGC", false)));
        QVERIFY(clients.back());
    }
    QTRY_COMPARE_WITH_TIMEOUT(caster.clientCount(), int(RTCMCaster::MAX_CLIENTS), TestTimeout::mediumMs());
    const auto extra = connectTo(caster, casterRequest("QGC", false));
    QVERIFY(extra);
    QVERIFY(waitForClosed(*extra));
    QCOMPARE(caster.clientCount(), int(RTCMCaster::MAX_CLIENTS));
}

UT_REGISTER_TEST(RTCMCasterTest)
