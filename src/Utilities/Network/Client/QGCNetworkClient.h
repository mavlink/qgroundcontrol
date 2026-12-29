#pragma once

#include <QtCore/QString>
#include <QtNetwork/QSslConfiguration>

class QAbstractSocket;
class QObject;
class QNetworkAccessManager;
class QNetworkRequest;

namespace QGCNetworkHelper {

/// Base64-encoded UTF-8 username:password, without the authentication scheme.
QString createBasicAuthCredentials(const QString& username, const QString& password);
void setBasicAuth(QNetworkRequest& request, const QString& credentials);
void setBasicAuth(QNetworkRequest& request, const QString& username, const QString& password);
void setBearerToken(QNetworkRequest& request, const QString& token);

/// "<application>/<version> (Qt <version>)".
QString defaultUserAgent();

/// The default TLS configuration restricted to TLS 1.2 or later.
QSslConfiguration createSslConfig();

QNetworkAccessManager* createNetworkManager(QObject* parent = nullptr);
void configureProxy(QNetworkAccessManager* manager);

/// Probes an idle connection, so that a peer that vanished is noticed after about a minute. Qt ignores socket options set
/// before the connection.
void enableTcpKeepAlive(QAbstractSocket& socket);

}  // namespace QGCNetworkHelper
