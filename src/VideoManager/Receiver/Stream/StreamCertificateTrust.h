#pragma once

#include <cstdint>

#include <QtCore/QString>

class QSslCertificate;
class QUrl;

/// Which rtsps:// servers with a certificate the system doesn't trust are played all the same: those whose certificate
/// is self-signed, once the user opted in. The first certificate an endpoint presents is trusted, and only that one
/// from then on. Its name isn't looked at, as a camera's rarely is the address it is reached at.
namespace StreamCertificateTrust {

/// The port of an rtsps:// URL without one.
inline constexpr int kDefaultPort = 322;

struct Policy
{
    bool acceptSelfSigned = false;
    /// digest() of the certificate trusted for the endpoint; empty while there is none.
    QString trustedDigest;
};

enum class Verdict : uint8_t
{
    Accepted,
    NotTrusted,  ///< Not self-signed, or not valid at this time.
    NotOptedIn,  ///< Self-signed: the user could accept it.
    Changed,     ///< Self-signed, but another one than the endpoint's trusted one.
};

/// What becomes of @p certificate, which failed the validation for its issuer or name alone.
Verdict judge(const QSslCertificate& certificate, const Policy& policy);

QString digest(const QSslCertificate& certificate);

/// "host:port" of an rtsps:// URL; empty for any other.
QString endpoint(const QUrl& url);

/// The digest that @p trusted, VideoSettings::trustedCertificates, holds for @p endpoint; empty for none.
QString trustedDigest(const QString& trusted, const QString& endpoint);
/// @p trusted with @p digest for @p endpoint, which it has none for yet.
QString withTrusted(const QString& trusted, const QString& endpoint, const QString& digest);

}  // namespace StreamCertificateTrust
