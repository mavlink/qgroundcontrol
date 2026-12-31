#include <QtCore/QCoreApplication>
#include <QtCore/QSettings>
#include <QtCore/QStandardPaths>
#include <QtCore/QTemporaryDir>

#include "AppSettings.h"
#include "SettingsManager.h"
#include "Vehicle.h"
#include "VideoSettings.h"

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    QStandardPaths::setTestModeEnabled(true);
    QTemporaryDir directory;
    if (!directory.isValid()) {
        return 1;
    }
    QCoreApplication::setOrganizationName(QStringLiteral("QGCVehicleConsumer"));
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.path());
    QSettings().setValue(QStringLiteral("savePath"), directory.path());
    SettingsManager::instance()->init({MAV_AUTOPILOT_GENERIC}, {});

    Vehicle vehicle(MAV_AUTOPILOT_GENERIC, MAV_TYPE_QUADROTOR);
    if (!vehicle.isOfflineEditingVehicle() || !vehicle.genericFirmware() || vehicle.motorCount() != 4) {
        return 2;
    }
    if (vehicle.cameraManager() || !vehicle.staticCameraList().isEmpty() || vehicle.gimbalController() || vehicle.missionManager()) {
        return 3;
    }

    SettingsManager::instance()->appSettings()->offlineEditingHoverSpeed()->setRawValue(7.5);
    return vehicle.defaultHoverSpeed() == 7.5 ? 0 : 4;
}
