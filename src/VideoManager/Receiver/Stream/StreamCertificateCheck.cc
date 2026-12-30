#include "StreamCertificateCheck.h"

#include <algorithm>
#include <utility>

#include <QtCore/QDir>
#include <QtCore/QStringList>
#include <QtCore/QUrl>
#include <QtNetwork/QNetworkProxy>
#include <QtNetwork/QSslConfiguration>
#include <QtNetwork/QSslError>
#include <QtNetwork/QSslSocket>

namespace {

/// Qt doesn't read these variables. Trusting more than FFmpeg does is harmless: the failure is then reported as
/// FFmpeg names it.
QSslConfiguration ffmpegTrust()
{
    QSslConfiguration configuration = QSslConfiguration::defaultConfiguration();
    if (const QString file = qEnvironmentVariable("SSL_CERT_FILE"); !file.isEmpty()) {
        (void) configuration.addCaCertificates(file);
    }
    const QStringList directories = qEnvironmentVariable("SSL_CERT_DIR").split(QDir::listSeparator(), Qt::SkipEmptyParts);
    for (const QString& directory : directories) {
        (void) configuration.addCaCertificates(directory + QStringLiteral("/*"), QSsl::Pem, QSslCertificate::PatternSyntax::Wildcard);
    }
    return configuration;
}

/// Whether @p error is about the certificate's issuer or name, which StreamCertificateTrust::judge() stands in for.
bool isIssuerOrNameError(const QSslError& error)
{
    switch (error.error()) {
    case QSslError::SelfSignedCertificate:
    case QSslError::SelfSignedCertificateInChain:
    case QSslError::UnableToGetLocalIssuerCertificate:
    case QSslError::UnableToVerifyFirstCertificate:
    case QSslError::CertificateUntrusted:
    case QSslError::HostNameMismatch:
        return true;
    default:
        return false;
    }
}

}  // namespace

StreamCertificateCheck::StreamCertificateCheck(QObject* parent, RuntimeScheduler* scheduler)
    : QObject(parent)
    , _timeout(RuntimeScheduler::orDefault(scheduler, this), this)
{}

StreamCertificateCheck::~StreamCertificateCheck()
{
    cancel();
}

bool StreamCertificateCheck::appliesTo(const QUrl& url)
{
    return url.scheme() == QLatin1String("rtsps");
}

void StreamCertificateCheck::start(const QUrl& url, const StreamCertificateTrust::Policy& policy, std::chrono::milliseconds timeout)
{
    cancel();
    _policy = policy;
    _result = {};
    _socket = new QSslSocket(this);
    _socket->setSslConfiguration(ffmpegTrust());
    // FFmpeg takes a proxy from this variable, as Qt does on Linux, but not the one set up in the system, as Android's
    // for a Wi-Fi network.
    if (!qEnvironmentVariable("http_proxy").startsWith(QLatin1String("http://"))) {
        _socket->setProxy(QNetworkProxy::NoProxy);
    }
    (void) connect(_socket, &QSslSocket::sslErrors, this, &StreamCertificateCheck::_judge);
    (void) connect(_socket, &QSslSocket::encrypted, this, &StreamCertificateCheck::_finish);
    (void) connect(_socket, &QSslSocket::errorOccurred, this, [this] {
        if (_result.reason.isEmpty()) {
            _result.failure = _socket->errorString();
        }
        _finish();
    });
    (void) _timeout.schedule(timeout, [this] {
        _result.failure = tr("the server doesn't answer");
        _finish();
    });
    _socket->connectToHostEncrypted(url.host(), static_cast<quint16>(url.port(StreamCertificateTrust::kDefaultPort)));
}

void StreamCertificateCheck::cancel()
{
    _timeout.cancel();
    if (QSslSocket* const socket = std::exchange(_socket, nullptr)) {
        // Later, as this may run in one of its signals.
        (void) disconnect(socket, nullptr, this, nullptr);
        socket->deleteLater();
    }
}

void StreamCertificateCheck::_judge(const QList<QSslError>& errors)
{
    // None is ignored, so the socket gives up on the handshake and reports it as an error.
    QStringList reasons;
    for (const QSslError& error : errors) {
        reasons.append(error.errorString());
    }
    _result.reason = reasons.join(QStringLiteral("; "));
    const QSslCertificate certificate = _socket->peerCertificate();
    _result.verdict = std::ranges::all_of(errors, isIssuerOrNameError) ? StreamCertificateTrust::judge(certificate, _policy) : StreamCertificateTrust::Verdict::NotTrusted;
    if (_result.verdict == StreamCertificateTrust::Verdict::Accepted) {
        _result.certificate = certificate;
        _result.address = _socket->peerAddress();
    }
}

void StreamCertificateCheck::_finish()
{
    cancel();
    emit finished(_result);
}
