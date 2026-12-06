#include "JoystickManager.h"

#include "AppMessages.h"
#include "Joystick.h"
#include "JoystickManagerSettings.h"
#include "JoystickSDL.h"
#include "MultiVehicleManager.h"
#include "QGCLoggingCategory.h"
#include "SDLJoystick.h"
#include "SettingsManager.h"
#include "Vehicle.h"

#ifdef Q_OS_ANDROID
#include "AndroidEvents.h"
#endif

using JoystickBackend = JoystickSDL;

#include <algorithm>

#include <QtCore/QApplicationStatic>
#include <QtCore/QPointer>
#if !defined(Q_OS_IOS) && !defined(Q_OS_ANDROID)
#include <QtCore/QProcess>
#endif
#include <QtCore/QSettings>
#include <QtGui/QVector3D>

QGC_LOGGING_CATEGORY(JoystickManagerLog, "Joystick.JoystickManager")

Q_APPLICATION_STATIC(JoystickManager, _joystickManager);

namespace {
constexpr const char* kCommandActionsArray = "JoystickCommandActions";
constexpr const char* kCommandActionNameKey = "name";
constexpr const char* kCommandActionCommandKey = "command";
}  // namespace

JoystickManager::JoystickManager(QObject *parent)
    : QObject(parent)
    , _joystickManagerSettings(SettingsManager::instance()->joystickManagerSettings())
{
    qCDebug(JoystickManagerLog) << this;

    // SDL_PumpEvents() must be called from main thread for device add/remove events
    _pollTimer.setInterval(500);
    (void) connect(&_pollTimer, &QTimer::timeout, this, []() {
        SDLJoystick::pumpEvents();
    });

    (void) connect(_joystickManagerSettings->activeJoystickName(), &Fact::rawValueChanged, this, [this](const QVariant &value) {
        QString joystickName = value.toString();
        _setActiveJoystickByName(joystickName);
    });

    (void) connect(_joystickManagerSettings->joystickEnabledVehiclesIds(), &Fact::rawValueChanged, this, [this](const QVariant &value) {
        Q_UNUSED(value);
        auto multiVehicleManager = MultiVehicleManager::instance();
        auto activeVehicle = multiVehicleManager->activeVehicle();
        if (activeVehicle && _activeJoystick) {
            if (_joystickEnabledForVehicle(activeVehicle)) {
                _activeJoystick->_startPollingForActiveVehicle();
            } else {
                _activeJoystick->_stopAllPollingForVehicle();
            }
        }
        emit activeJoystickEnabledForActiveVehicleChanged();
    });

    (void) connect(MultiVehicleManager::instance(), &MultiVehicleManager::activeVehicleChanged, this, &JoystickManager::_activeVehicleChanged);

    _loadCommandActions();

#ifdef Q_OS_ANDROID
    // Re-scan for joysticks when app resumes - devices may have connected/disconnected while backgrounded
    (void) connect(AndroidEvents::instance(), &AndroidEvents::resumed, this, &JoystickManager::_checkForAddedOrRemovedJoysticks);
#endif
}

JoystickManager::~JoystickManager()
{
    _pollTimer.stop();

    for (QMap<QString, Joystick*>::key_value_iterator it = _name2JoystickMap.keyValueBegin(); it != _name2JoystickMap.keyValueEnd(); ++it) {
        qCDebug(JoystickManagerLog) << "Releasing joystick:" << it->first;
        it->second->stop();
        delete it->second;
    }

    // Cache contains the same joystick instances tracked in _name2JoystickMap.
    // We already deleted those above, so clear cache pointers only.
    JoystickBackend::shutdown(false);

    qCDebug(JoystickManagerLog) << this;
}

JoystickManager *JoystickManager::instance()
{
    return _joystickManager();
}

void JoystickManager::init()
{
    if (!JoystickBackend::init()) {
        return;
    }

    _checkForAddedOrRemovedJoysticks();
    _updatePollingTimer();
}

void JoystickManager::_checkForAddedOrRemovedJoysticks()
{
    qCDebug(JoystickManagerLog) << "Checking for added/removed joysticks, current count:" << _name2JoystickMap.size();

    QMap<QString, Joystick*> newJoystickMap = JoystickBackend::discover();

    qCDebug(JoystickManagerLog) << "Discovery returned" << newJoystickMap.size() << "joysticks";

    QString activeJoystickName;
    if (_activeJoystick) {
        for (auto it = _name2JoystickMap.keyValueBegin(); it != _name2JoystickMap.keyValueEnd(); ++it) {
            if (it->second == _activeJoystick) {
                activeJoystickName = it->first;
                break;
            }
        }
    }

    if (_activeJoystick && (activeJoystickName.isEmpty() || !newJoystickMap.contains(activeJoystickName))) {
        qCDebug(JoystickManagerLog) << "Active joystick removed:"
                                    << (activeJoystickName.isEmpty() ? QStringLiteral("<stale>") : activeJoystickName);
        _setActiveJoystick(nullptr);
    }

    // Check to see if our current mapping contains any joysticks that are not in the new mapping
    // If so, those joysticks have been unplugged, and need to be cleaned up
    for (QMap<QString, Joystick*>::key_value_iterator it = _name2JoystickMap.keyValueBegin(); it != _name2JoystickMap.keyValueEnd(); ++it) {
        if (!newJoystickMap.contains(it->first)) {
            auto key = it->first;
            auto joystick = it->second;
            qCDebug(JoystickManagerLog) << "Joystick disconnected, releasing:" << key;
            joystick->_stopAllPollingForVehicle();
            joystick->stop();
            joystick->deleteLater();
        }
    }

    for (auto it = newJoystickMap.keyValueBegin(); it != newJoystickMap.keyValueEnd(); ++it) {
        Joystick* joystick = it->second;
        // A recreated joystick keeps its name but is a new object, so key the connection on the pointer
        if (_name2JoystickMap.value(it->first) != joystick) {
            if (!_name2JoystickMap.contains(it->first)) {
                qCDebug(JoystickManagerLog) << "New joystick added:" << it->first;
            }
            (void) connect(joystick->settings()->rawJoystick(), &Fact::rawValueChanged, this,
                           [this, joystick]() { _handleRawJoystickModeChanged(joystick); });
        }
    }

    _name2JoystickMap = newJoystickMap;

    _setActiveJoystickFromSettings();
    _updatePollingTimer();

    emit availableJoystickNamesChanged();
}

void JoystickManager::_handleRawJoystickModeChanged(Joystick* joystick)
{
    // Everything is deferred: rediscovery swaps the active joystick, which synchronously tears
    // down and reloads the QML joystick setup page, so queueing unwinds the stack of the fact
    // change that got us here (typically a click handler inside that very page). Deferring the
    // effective-change check and cleanup as well coalesces rapid toggles within one event-loop
    // turn into a no-op, instead of stopping a joystick that rediscovery then reuses stopped.
    // The QPointer guards against an earlier queued change having already recreated the object.
    QMetaObject::invokeMethod(
        this,
        [this, joystick = QPointer<Joystick>(joystick)]() {
            if (!joystick) {
                return;
            }

            const bool rawJoystickMode = joystick->settings()->rawJoystick()->rawValue().toBool();
            if (!joystick->gamepadMappingAvailable() || (joystick->rawJoystickMode() == rawJoystickMode)) {
                // No effective change
                return;
            }

            qCDebug(JoystickManagerLog) << "Raw joystick mode for" << joystick->name() << "changed to"
                                        << rawJoystickMode << "- recreating joystick, calibration must be redone";

            // Rediscovery does this too, before it builds a replacement. Doing it here as well covers
            // a device that has been unplugged by then, which rediscovery never sees.
            joystick->_invalidateModeDependentSettings();

            // Clear configuration polling first: a dead thread with PollingForConfiguration still set
            // would be force-restarted by _stopAllPollingForVehicle() on an object slated for deletion
            if (joystick->_pollingFlags.testFlag(Joystick::PollingForConfiguration)) {
                joystick->_stopPollingForConfiguration();
            }
            joystick->_stopAllPollingForVehicle();
            joystick->stop();

            _checkForAddedOrRemovedJoysticks();
        },
        Qt::QueuedConnection);
}

void JoystickManager::_setActiveJoystickFromSettings()
{
    QString activeJoystickName = _joystickManagerSettings->activeJoystickName()->rawValue().toString();

    // Auto-select first available joystick if:
    // - No joystick name is saved in settings, OR
    // - Saved joystick name doesn't match any currently connected joystick
    if (activeJoystickName.isEmpty() || !_name2JoystickMap.contains(activeJoystickName)) {
        if (_name2JoystickMap.isEmpty()) {
            return;
        }

        activeJoystickName = _name2JoystickMap.first()->name();
        _joystickManagerSettings->activeJoystickName()->setRawValue(activeJoystickName);
        qCDebug(JoystickManagerLog) << "Auto-selecting first available joystick:" << activeJoystickName;
    }

    _setActiveJoystickByName(activeJoystickName);
}

Joystick *JoystickManager::activeJoystick()
{
    return _activeJoystick;
}

bool JoystickManager::activeJoystickEnabledForActiveVehicle() const
{
    Vehicle *activeVehicle = MultiVehicleManager::instance()->activeVehicle();
    if (!activeVehicle || !_activeJoystick) {
        return false;
    }
    return _joystickEnabledForVehicle(activeVehicle);
}

void JoystickManager::setActiveJoystickEnabledForActiveVehicle(bool enabled)
{
    Vehicle *activeVehicle = MultiVehicleManager::instance()->activeVehicle();
    if (activeVehicle) {
        _setJoystickEnabledForVehicle(activeVehicle, enabled);
    }
}

void JoystickManager::_setActiveJoystick(Joystick *newActiveJoystick)
{
    if (newActiveJoystick && !_name2JoystickMap.contains(newActiveJoystick->name())) {
        qCWarning(JoystickManagerLog) << "Set active not in map" << newActiveJoystick->name();
        return;
    }

    if (_activeJoystick == newActiveJoystick) {
        return;
    }

    // Cleanup old active joystick
    if (_activeJoystick) {
        _activeJoystick->_stopAllPollingForVehicle();
        _activeJoystick = nullptr;
        emit activeJoystickChanged(nullptr);
    }

    if (newActiveJoystick) {
        qCDebug(JoystickManagerLog) << "Set active:" << newActiveJoystick->name();

        _activeJoystick = newActiveJoystick;

        auto multiVehicleManager = MultiVehicleManager::instance();
        auto activeVehicle = multiVehicleManager->activeVehicle();

        if (activeVehicle) {
            if (_activeJoystick->requiresCalibration() && _joystickEnabledForVehicle(activeVehicle)) {
                qCWarning(JoystickManagerLog) << "Active joystick not calibrated but enabled, cannot start polling for active vehicle. Setting joystick for vehicle to disabled.";
                setActiveJoystickEnabledForActiveVehicle(false);
            } else if (_joystickEnabledForVehicle(activeVehicle)) {
                _activeJoystick->_startPollingForActiveVehicle();
            }
        }

        emit activeJoystickChanged(_activeJoystick);
        emit activeJoystickEnabledForActiveVehicleChanged();
    }
}

void JoystickManager::_setActiveJoystickByName(const QString &name)
{
    if (name.isEmpty() || !_name2JoystickMap.contains(name)) {
        _setActiveJoystick(nullptr);
        return;
    }

    _setActiveJoystick(_name2JoystickMap[name]);
}

void JoystickManager::_activeVehicleChanged(Vehicle *activeVehicle)
{
    if (!_activeJoystick) {
        return;
    }

    _activeJoystick->_stopAllPollingForVehicle();

    if (activeVehicle && _joystickEnabledForVehicle(activeVehicle)) {
        if (!_activeJoystick->settings()->calibrated()->rawValue().toBool()) {
            qCWarning(JoystickManagerLog) << "Active joystick not calibrated but enabled, cannot start polling for active vehicle. Setting joystick to disabled.";
            setActiveJoystickEnabledForActiveVehicle(false);
            return;
        }
        _activeJoystick->_startPollingForActiveVehicle();
    }

    emit activeJoystickEnabledForActiveVehicleChanged();
}

bool JoystickManager::_joystickEnabledForVehicle(Vehicle *vehicle) const
{
    const QStringList vehicleIds = _joystickManagerSettings->joystickEnabledVehiclesIds()->rawValue().toString().split(",", Qt::SkipEmptyParts);
    return vehicleIds.contains(QString::number(vehicle->id()));
}

void JoystickManager::_setJoystickEnabledForVehicle(Vehicle *vehicle, bool enabled)
{
    QStringList vehicleIds = _joystickManagerSettings->joystickEnabledVehiclesIds()->rawValue().toString().split(",", Qt::SkipEmptyParts);
    const QString vehicleIdStr = QString::number(vehicle->id());

    if (enabled) {
        if (!vehicleIds.contains(vehicleIdStr)) {
            vehicleIds.append(vehicleIdStr);
        }
    } else {
        vehicleIds.removeAll(vehicleIdStr);
    }

    _joystickManagerSettings->joystickEnabledVehiclesIds()->setRawValue(vehicleIds.join(","));
}

void JoystickManager::_handleUpdateComplete(int instanceId)
{
    Joystick *joystick = _findJoystickByInstanceId(instanceId);
    if (joystick) {
        emit joystick->updateComplete();
    }
}

void JoystickManager::_handleBatteryUpdated(int instanceId)
{
    Joystick *joystick = _findJoystickByInstanceId(instanceId);
    if (joystick) {
        qCDebug(JoystickManagerLog) << "Battery updated for" << joystick->name();
        emit joystick->batteryStateChanged();
    }
}

void JoystickManager::_handleGamepadRemapped(int instanceId)
{
    Joystick *joystick = _findJoystickByInstanceId(instanceId);
    if (joystick) {
        qCDebug(JoystickManagerLog) << "Gamepad remapped:" << joystick->name();
        emit joystick->mappingRemapped();
    }
}

void JoystickManager::_handleTouchpadEvent(int instanceId, int touchpad, int finger, bool down, float x, float y, float pressure)
{
    Joystick *joystick = _findJoystickByInstanceId(instanceId);
    if (joystick) {
        emit joystick->touchpadEvent(touchpad, finger, down, x, y, pressure);
    }
}

void JoystickManager::_handleSensorUpdate(int instanceId, int sensor, float x, float y, float z)
{
    Joystick *joystick = _findJoystickByInstanceId(instanceId);
    if (joystick) {
        auto *sdlJoystick = qobject_cast<JoystickBackend*>(joystick);
        const QVector3D data(x, y, z);
        // SDL_SENSOR_ACCEL = 1, SDL_SENSOR_GYRO = 2
        if (sensor == 1 || sensor == 4 || sensor == 6) {  // ACCEL, ACCEL_L, ACCEL_R
            if (sdlJoystick) {
                sdlJoystick->updateCachedAccelData(data);
            } else {
                emit joystick->accelerometerDataUpdated(data);
            }
        } else if (sensor == 2 || sensor == 5 || sensor == 7) {  // GYRO, GYRO_L, GYRO_R
            if (sdlJoystick) {
                sdlJoystick->updateCachedGyroData(data);
            } else {
                emit joystick->gyroscopeDataUpdated(data);
            }
        }
    }
}

Joystick *JoystickManager::_findJoystickByInstanceId(int instanceId)
{
    for (Joystick *joystick : _name2JoystickMap) {
        if (auto *sdlJoystick = qobject_cast<JoystickBackend*>(joystick)) {
            if (sdlJoystick->instanceId() == instanceId) {
                return joystick;
            }
        }
    }
    return nullptr;
}

QStringList JoystickManager::linkedGroupMembers(const QString &groupId) const
{
    QStringList members;
    if (groupId.isEmpty()) {
        return members;
    }

    for (auto it = _name2JoystickMap.constBegin(); it != _name2JoystickMap.constEnd(); ++it) {
        if (it.value()->linkedGroupId() == groupId) {
            members.append(it.key());
        }
    }
    return members;
}

Joystick *JoystickManager::joystickByName(const QString &name) const
{
    return _name2JoystickMap.value(name, nullptr);
}

void JoystickManager::_updatePollingTimer()
{
    if (!_pollTimer.isActive()) {
        qCDebug(JoystickManagerLog) << "Starting SDL event pump timer";
        _pollTimer.start();
    }
}

QVariantList JoystickManager::commandActions() const
{
    QVariantList list;
    for (const CommandAction_t& commandAction : _commandActions) {
        list.append(QVariantMap{
            {QString::fromLatin1(kCommandActionNameKey), commandAction.name},
            {QString::fromLatin1(kCommandActionCommandKey), commandAction.command},
        });
    }
    return list;
}

void JoystickManager::setCommandActions(const QVariantList& commandActions)
{
    QList<CommandAction_t> newCommandActions;
    QStringList names;
    for (const QVariant& commandActionVariant : commandActions) {
        const QVariantMap commandActionMap = commandActionVariant.toMap();
        CommandAction_t commandAction;
        commandAction.name = commandActionMap.value(QString::fromLatin1(kCommandActionNameKey)).toString().trimmed();
        commandAction.command =
            commandActionMap.value(QString::fromLatin1(kCommandActionCommandKey)).toString().trimmed();
        if (commandAction.name.isEmpty() || names.contains(commandAction.name)) {
            continue;
        }
        names.append(commandAction.name);
        newCommandActions.append(commandAction);
    }

    _commandActions = newCommandActions;
    _saveCommandActions();
    emit commandActionsChanged();
}

bool JoystickManager::commandActionsSupported()
{
#if !defined(Q_OS_IOS) && !defined(Q_OS_ANDROID)
    return true;
#else
    return false;
#endif
}

QString JoystickManager::commandActionTitle(const QString& name)
{
    return QStringLiteral("Command: %1").arg(name);
}

void JoystickManager::runCommandAction(const QString& name)
{
    const auto it = std::find_if(_commandActions.cbegin(), _commandActions.cend(),
                                 [&name](const CommandAction_t& commandAction) { return commandAction.name == name; });
    if (it == _commandActions.cend()) {
        qCWarning(JoystickManagerLog) << "Unknown command action" << name;
        return;
    }
    if (it->command.isEmpty()) {
        return;
    }

#if !defined(Q_OS_IOS) && !defined(Q_OS_ANDROID)
    qCDebug(JoystickManagerLog) << "Running command action" << name << ":" << it->command;

    QProcess* const process = new QProcess(this);
    process->setProcessChannelMode(QProcess::MergedChannels);
    (void) connect(process, &QProcess::finished, this, [process, name](int exitCode, QProcess::ExitStatus exitStatus) {
        if ((exitStatus != QProcess::NormalExit) || (exitCode != 0)) {
            qCWarning(JoystickManagerLog)
                << "Command action" << name << "failed, exit code:" << exitCode << "output:" << process->readAll();
            QGC::showAppMessage(tr("Joystick command \"%1\" failed (exit code %2).").arg(name).arg(exitCode));
        }
        process->deleteLater();
    });
    (void) connect(process, &QProcess::errorOccurred, this, [process, name](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            qCWarning(JoystickManagerLog) << "Command action" << name << "failed to start:" << process->errorString();
            QGC::showAppMessage(tr("Joystick command \"%1\" could not be started.").arg(name));
            process->deleteLater();
        }
    });
#ifdef Q_OS_WIN
    process->start(QStringLiteral("cmd.exe"), {QStringLiteral("/C"), it->command});
#else
    process->start(QStringLiteral("/bin/sh"), {QStringLiteral("-c"), it->command});
#endif
#else
    qCWarning(JoystickManagerLog) << "Command actions are not supported on this platform:" << name;
#endif
}

void JoystickManager::_loadCommandActions()
{
    _commandActions.clear();

    QSettings settings;
    const int count = settings.beginReadArray(QString::fromLatin1(kCommandActionsArray));
    for (int i = 0; i < count; i++) {
        settings.setArrayIndex(i);
        CommandAction_t commandAction;
        commandAction.name = settings.value(QString::fromLatin1(kCommandActionNameKey)).toString();
        commandAction.command = settings.value(QString::fromLatin1(kCommandActionCommandKey)).toString();
        if (!commandAction.name.isEmpty()) {
            _commandActions.append(commandAction);
        }
    }
    settings.endArray();
}

void JoystickManager::_saveCommandActions()
{
    QSettings settings;
    settings.remove(QString::fromLatin1(kCommandActionsArray));
    settings.beginWriteArray(QString::fromLatin1(kCommandActionsArray), static_cast<int>(_commandActions.size()));
    for (int i = 0; i < _commandActions.size(); i++) {
        settings.setArrayIndex(i);
        settings.setValue(QString::fromLatin1(kCommandActionNameKey), _commandActions[i].name);
        settings.setValue(QString::fromLatin1(kCommandActionCommandKey), _commandActions[i].command);
    }
    settings.endArray();
}
