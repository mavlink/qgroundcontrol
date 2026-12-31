#include <QtCore/QCoreApplication>
#include <QtCore/QStandardPaths>
#include <QtCore/QTemporaryFile>
#include <QtCore/QTextStream>

#include "ComponentInformationManager.h"
#include "OfflineTransport.h"
#include "ParameterManager.h"

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    QStandardPaths::setTestModeEnabled(true);

    QTemporaryFile file;
    const QByteArray row("42\t9\tOFFLINE_TEST\t-7\t2\t0\n");
    if (!file.open() || file.write(row) != row.size()) {
        return 1;
    }
    file.close();

    OfflineTransport transport;
    ComponentInformationManager components(nullptr);
    VehicleStateContext state;
    state.owner = &app;
    int defaultComponentId = MAV_COMP_ID_ALL;
    ParameterManager manager(
        state,
        ParameterManager::Services{
            .transport = transport,
            .components = components,
            .offlineFile = file.fileName(),
            .defaultComponentId = [&defaultComponentId]() { return defaultComponentId; },
            .setOfflineComponentId = [&defaultComponentId](int id) { defaultComponentId = id; },
        });

    const QString name = QStringLiteral("OFFLINE_TEST");
    if (!manager.parametersReady() || defaultComponentId != 9 || manager.componentIds() != QList<int>{9} || !manager.parameterExists(ParameterManager::defaultComponentId, name)) {
        return 2;
    }
    const Fact* const fact = manager.getParameter(ParameterManager::defaultComponentId, name);
    if (fact != manager.getParameter(9, name) || fact->rawValue().toInt() != -7 || fact->componentId() != 9) {
        return 3;
    }

    QString exported;
    QTextStream stream(&exported);
    manager.writeParametersToStream(stream);
    return exported.endsWith(QStringLiteral("42\t9\tOFFLINE_TEST\t-7\t2\n")) ? 0 : 4;
}
