#include "StreamCertificateCheckTest.h"

#include <chrono>

#include <QtCore/QScopeGuard>
#include <QtCore/QUrl>
#include <QtNetwork/QNetworkProxy>
#include <QtNetwork/QSslSocket>
#include <QtNetwork/QTcpServer>
#include <QtTest/QSignalSpy>

#include "StreamCertificateCheck.h"

void StreamCertificateCheckTest::_testPassesOverSystemProxy()
{
    if (!QSslSocket::supportsSsl()) {
        QSKIP("No TLS backend available");
    }
    if (qEnvironmentVariableIsSet("http_proxy")) {
        QSKIP("FFmpeg takes this proxy too");
    }

    // FFmpeg, which plays the stream, doesn't know of it.
    QTcpServer proxy;
    QVERIFY(proxy.listen(QHostAddress::LocalHost));
    QSignalSpy proxied(&proxy, &QTcpServer::newConnection);
    QNetworkProxy::setApplicationProxy(QNetworkProxy(QNetworkProxy::HttpProxy, proxy.serverAddress().toString(), proxy.serverPort()));
    const auto restoreProxy = qScopeGuard([] { QNetworkProxyFactory::setUseSystemConfiguration(true); });

    // An address for documentation, where nobody answers: Qt takes no proxy to a loopback one.
    StreamCertificateCheck check;
    QSignalSpy finished(&check, &StreamCertificateCheck::finished);
    check.start(QUrl(QStringLiteral("rtsps://192.0.2.1/stream")), {}, std::chrono::milliseconds(500));
    QVERIFY(!finished.isEmpty() || finished.wait(TestTimeout::mediumMs()));
    QCOMPARE(proxied.count(), 0);
}

UT_REGISTER_TEST(StreamCertificateCheckTest, TestLabel::Unit)
