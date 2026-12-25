#include "StreamCertificateTrust.h"

#include <algorithm>

#include <QtCore/QCryptographicHash>
#include <QtCore/QDateTime>
#include <QtCore/QStringList>
#include <QtCore/QUrl>
#include <QtNetwork/QSslCertificate>

namespace {

/// Between the "host:port|digest" entries of VideoSettings::trustedCertificates: in no host name.
constexpr QLatin1Char kEntrySeparator(' ');
constexpr QLatin1Char kDigestSeparator('|');

bool isSelfSigned(const QSslCertificate& certificate)
{
    if (certificate.isSelfSigned()) {
        return true;
    }
    // Qt's answer is no for one whose key usage leaves out signing certificates, as that of many devices does.
    const QList<QByteArray> attributes = certificate.subjectInfoAttributes();
    if (attributes.isEmpty() || (attributes != certificate.issuerInfoAttributes())) {
        return false;
    }
    return std::ranges::all_of(attributes, [&certificate](const QByteArray& attribute) { return certificate.subjectInfo(attribute) == certificate.issuerInfo(attribute); });
}

}  // namespace

StreamCertificateTrust::Verdict StreamCertificateTrust::judge(const QSslCertificate& certificate, const Policy& policy)
{
    const QDateTime now = QDateTime::currentDateTimeUtc();
    if (certificate.isNull() || !isSelfSigned(certificate) || (now < certificate.effectiveDate()) || (now > certificate.expiryDate())) {
        return Verdict::NotTrusted;
    }
    if (!policy.acceptSelfSigned) {
        return Verdict::NotOptedIn;
    }
    return (policy.trustedDigest.isEmpty() || (policy.trustedDigest == digest(certificate))) ? Verdict::Accepted : Verdict::Changed;
}

QString StreamCertificateTrust::digest(const QSslCertificate& certificate)
{
    return QString::fromLatin1(certificate.digest(QCryptographicHash::Sha256).toHex());
}

QString StreamCertificateTrust::endpoint(const QUrl& url)
{
    if ((url.scheme() != QLatin1String("rtsps")) || url.host().isEmpty()) {
        return {};
    }
    QUrl endpoint;
    endpoint.setHost(url.host());
    endpoint.setPort(url.port(kDefaultPort));
    // Brackets an IPv6 address.
    return endpoint.authority(QUrl::FullyEncoded);
}

QString StreamCertificateTrust::trustedDigest(const QString& trusted, const QString& endpoint)
{
    const QString prefix = endpoint + kDigestSeparator;
    const QStringList entries = trusted.split(kEntrySeparator, Qt::SkipEmptyParts);
    for (const QString& entry : entries) {
        if (entry.startsWith(prefix)) {
            return entry.sliced(prefix.size());
        }
    }
    return {};
}

QString StreamCertificateTrust::withTrusted(const QString& trusted, const QString& endpoint, const QString& digest)
{
    const QString entry = endpoint + kDigestSeparator + digest;
    return trusted.isEmpty() ? entry : (trusted + kEntrySeparator + entry);
}
