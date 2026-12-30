// These members need private application state. Only the test runner links their definitions.
#include "HealthAndArmingCheckReport.h"
#include "MultiVehicleManager.h"
#include "ParameterManager.h"
#include "PlanMasterController.h"
#include "QGCFileDialogController.h"
#include "SurfaceModel.h"
#include "SurfacePatchModel.h"
#include "Vehicle.h"

void HealthAndArmingCheckReport::setProblemsForTest(const QStringList& severities)
{
    _supported = true;
    QList<Check> checks;
    for (const QString& severity : severities) {
        checks.append(Check{
            .ackKey = static_cast<quint64>(checks.count()),
            .message = QStringLiteral("Test problem"),
            .severity = severity,
            .inCurrentMode = true,
        });
    }
    _rebuild(checks);
    emit updated();
}

void ParameterManager::setPendingWritesForTest(bool pending)
{
    const bool wasPending = (_pendingWritesCount > 0);
    _pendingWritesCount = pending ? 1 : 0;
    if (wasPending != pending) {
        emit pendingWritesChanged(pending);
    }
}

PlanMasterController::PlanMasterController(MAV_AUTOPILOT firmwareType, MAV_TYPE vehicleType, QObject* parent)
    : QObject(parent)
    , _multiVehicleMgr(MultiVehicleManager::instance())
    , _controllerVehicle(new Vehicle(firmwareType, vehicleType))
    , _managerVehicle(_controllerVehicle)
    , _missionController(this)
    , _geoFenceController(this)
    , _rallyPointController(this)
    , _useOfflineEditingSettings(false)
{
    _commonInit();
}

void QGCFileDialogController::setTestNextFileForAccept(const QString& file)
{
    _nextFile = file;
}

void QGCFileDialogController::setTestRejectNext()
{
    _nextFile = QString();
}

void SurfacePatchModel::drainUpdates()
{
    if (_surfaceModel) {
        _surfaceModel->drainUpdates();
    }
}
