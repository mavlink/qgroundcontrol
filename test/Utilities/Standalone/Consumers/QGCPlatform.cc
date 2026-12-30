#include <QtCore/QCoreApplication>

#include "RunGuard.h"

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    const QString key = QStringLiteral("QGCPlatformConsumer%1").arg(QCoreApplication::applicationPid());
    RunGuard first(key);
    RunGuard second(key);
    return first.tryToRun() && !second.tryToRun() ? 0 : 1;
}
