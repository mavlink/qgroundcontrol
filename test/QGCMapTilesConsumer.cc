#include <QtCore/QCoreApplication>

#include "ElevationMapProvider.h"
#include "QGCCachedTileSet.h"
#include "Terrain/ScriptedTerrainDataMonitor.h"

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    ScriptedTerrainDataMonitor monitor;
    QGCCachedTileSet tiles(QStringLiteral("Offline terrain"));
    tiles.setType(QString::fromLatin1(QGCTerrainElevationProvider::kProviderKey));
    tiles.setDataMonitor(&monitor);
    tiles.createDownloadTask();
    if (!tiles.downloading() || monitor.fetchCount != 1) {
        return 1;
    }

    tiles.cancelDownloadTask();
    monitor.answerHeldCheck(QByteArray(R"({"version":"1.0.1"})"));
    return monitor.versionChecked() && !tiles.downloading() ? 0 : 2;
}
