#pragma once

#include <QtCore/QCryptographicHash>
#include <QtCore/QList>
#include <QtCore/QString>
#include <QtNetwork/QSslCertificate>
#include <QtNetwork/QSslError>

namespace NTRIPTlsPolicy {

/// Binds the certificate's SHA-256 digest to one caster endpoint ("host:port").
[[nodiscard]] inline QString certificatePin(const QString& endpoint, const QSslCertificate& certificate)
{
    return endpoint + QLatin1Char('|') + QString::fromLatin1(certificate.digest(QCryptographicHash::Sha256).toHex());
}

/// True if the only fault is that the caster uses a self-signed certificate. Its name may then differ from the caster's,
/// as with a caster reached by IP address: anyone can put any name in such a certificate, and the pin identifies it.
/// Callers must also require opt-in and ignore only the supplied error objects.
[[nodiscard]] inline bool isSelfSignedOnly(const QList<QSslError>& errors)
{
    bool selfSigned = false;
    for (const QSslError& error : errors) {
        switch (error.error()) {
        case QSslError::SelfSignedCertificate:
        case QSslError::SelfSignedCertificateInChain:
            selfSigned = true;
            break;
        case QSslError::HostNameMismatch:
            if (error.certificate().isNull() || !error.certificate().isSelfSigned()) {
                return false;
            }
            break;
        case QSslError::UnableToGetLocalIssuerCertificate:
        case QSslError::UnableToVerifyFirstCertificate:
        case QSslError::CertificateUntrusted:
            if (error.certificate().isNull() || !error.certificate().isSelfSigned()) {
                return false;
            }
            selfSigned = true;
            break;
        default:
            return false;
        }
    }
    return selfSigned;
}

}  // namespace NTRIPTlsPolicy
