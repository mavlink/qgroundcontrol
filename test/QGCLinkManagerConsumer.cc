#include <QtCore/QCoreApplication>

#include "LinkManager.h"
#include "LogReplayConfiguration.h"

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    LinkManager manager;
    if (manager.linkTypeStrings().size() != LinkConfiguration::TypeLast) {
        return 1;
    }

    const SharedLinkConfigurationPtr config(manager.createConfiguration(LinkConfiguration::TypeLogReplay, QStringLiteral("Replay")));
    if (!qobject_cast<LogReplayConfiguration*>(config.get())) {
        return 2;
    }

    manager.shutdown();
    return manager.connectionsSuspended() && manager.links().isEmpty() ? 0 : 3;
}
