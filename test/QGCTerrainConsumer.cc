#include <QtCore/QCoreApplication>

#include "TerrainElevation.h"

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    TerrainElevation terrain;
    const auto result = terrain.heightsIfLoaded({QGeoCoordinate(89.0, 0.0)});
    return result && result->status == TerrainStatus::OutsideCoverage ? 0 : 1;
}
