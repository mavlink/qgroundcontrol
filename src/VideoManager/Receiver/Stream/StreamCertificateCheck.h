#pragma once

#include <chrono>

#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtNetwork/QHostAddress>
#include <QtNetwork/QSslCertificate>

#include "ScheduledTask.h"
#include "StreamCertificateTrust.h"

class QSslError;
class QSslSocket;
class QUrl;

/// Asks for the certificate of an rtsps:// stream's server: FFmpeg reports one it refused as an I/O error, like any other,
/// and has to be given one that is accepted though self-signed. Connects to the server for the TLS handshake only, and has Qt validate the certificate against
/// what FFmpeg trusts: the system's certificates, and those OpenSSL's environment variables name. One that fails is
/// judged by StreamCertificateTrust.
///
/// Threading: the owner's thread, whose event loop runs the check.
class StreamCertificateCheck : public QObject
{
    Q_OBJECT

public:
    struct Result
    {
        StreamCertificateTrust::Verdict verdict = StreamCertificateTrust::Verdict::Accepted;
        /// Why the certificate isn't trusted by itself, for the log; empty when it is, or the server didn't present one.
        QString reason;
        /// Why the server didn't get as far as its certificate; empty when it did.
        QString failure;
        /// For a certificate with such a reason that is accepted: itself, and the server that presented it.
        QSslCertificate certificate = QSslCertificate();
        QHostAddress address;
    };

    explicit StreamCertificateCheck(QObject* parent = nullptr, RuntimeScheduler* scheduler = nullptr);
    ~StreamCertificateCheck() override;

    /// Whether @p url is of a stream sent over TLS.
    static bool appliesTo(const QUrl& url);

    /// Checks the server of @p url by @p policy, for at most @p timeout; a running check is dropped.
    void start(const QUrl& url, const StreamCertificateTrust::Policy& policy, std::chrono::milliseconds timeout);
    /// Drops the check, if any, without finished().
    void cancel();

    bool running() const { return _socket != nullptr; }

signals:
    void finished(const StreamCertificateCheck::Result& result);

private:
    void _judge(const QList<QSslError>& errors);
    void _finish();

    QSslSocket* _socket = nullptr;
    ScheduledTask _timeout;
    StreamCertificateTrust::Policy _policy;
    Result _result;
};
