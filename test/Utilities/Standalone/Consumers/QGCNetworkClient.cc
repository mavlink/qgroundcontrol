#include "QGCNetworkClient.h"

int main()
{
    return QGCNetworkHelper::createBasicAuthCredentials(QStringLiteral("user"), QStringLiteral("pass")) == QStringLiteral("dXNlcjpwYXNz") ? 0 : 1;
}
