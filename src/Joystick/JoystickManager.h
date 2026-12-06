#pragma once

#include <QtCore/QObject>
#include <QtCore/QTimer>
#include <QtCore/QVariantList>
#include <QtQmlIntegration/QtQmlIntegration>

class Joystick;
class QNetworkAccessManager;
class JoystickManagerSettings;
class Vehicle;

class JoystickManager : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("")
    Q_MOC_INCLUDE("Joystick.h")

    // clang-format off
    /// false on platforms that cannot run shell commands (Android, iOS); REST commands run everywhere
    Q_PROPERTY(bool shellCommandsSupported READ shellCommandsSupported CONSTANT)

    /// List of available joystick names
    ///     Note: The active joystick name may be not in this list if the joystick is not currently connected
    Q_PROPERTY(QStringList  availableJoystickNames                READ availableJoystickNames                                                               NOTIFY availableJoystickNamesChanged)
    Q_PROPERTY(Joystick*    activeJoystick                        READ activeJoystick                                                                       NOTIFY activeJoystickChanged)
    Q_PROPERTY(bool         activeJoystickEnabledForActiveVehicle READ activeJoystickEnabledForActiveVehicle WRITE setActiveJoystickEnabledForActiveVehicle NOTIFY activeJoystickEnabledForActiveVehicleChanged)
    /// Number of connected joysticks
    Q_PROPERTY(int          joystickCount                         READ joystickCount                                                                        NOTIFY availableJoystickNamesChanged)
    /// Commands that can be assigned to joystick buttons, as a list of
    /// { name, type, command, method, url, headers, body, insecure } maps. type is "shell" (command) or "rest"
    /// (method, url, headers with one "Name: value" per line, body, insecure to ignore TLS certificate errors).
    Q_PROPERTY(QVariantList commandActions                        READ commandActions                        WRITE setCommandActions                        NOTIFY commandActionsChanged)
    // clang-format on

#ifdef QGC_UNITTEST_BUILD
    friend class JoystickManagerTest;
    friend class JoystickSetupUITest;
    friend class JoystickVehicleTest;
#endif

public:
    explicit JoystickManager(QObject* parent = nullptr);
    ~JoystickManager() override;

    static JoystickManager* instance();

    QStringList availableJoystickNames() const { return _name2JoystickMap.keys(); }
    int joystickCount() const { return _name2JoystickMap.count(); }

    Joystick* activeJoystick();
    bool activeJoystickEnabledForActiveVehicle() const;
    void setActiveJoystickEnabledForActiveVehicle(bool enabled);

    /// Get all joysticks in a linked group
    /// Returns empty list if groupId is empty or no matches found
    Q_INVOKABLE QStringList linkedGroupMembers(const QString& groupId) const;

    /// Get joystick by name (returns nullptr if not found)
    Q_INVOKABLE Joystick* joystickByName(const QString& name) const;

    QVariantList commandActions() const;
    /// Replaces and saves the command list; entries without a name or with a repeated name are dropped
    void setCommandActions(const QVariantList& commandActions);
    static bool shellCommandsSupported();
    /// @return The button action title for the command named @p name
    static QString commandActionTitle(const QString& name);
    /// Runs the command named @p name, through the platform shell or as an HTTP request; must be called on the
    /// manager's thread
    void runCommandAction(const QString& name);

signals:
    void activeJoystickChanged(Joystick* joystick);
    void activeJoystickEnabledForActiveVehicleChanged();
    void availableJoystickNamesChanged();
    void commandActionsChanged();

public slots:
    void init();

private slots:
    /// Checks for added or removed joysticks and updates the internal map accordingly
    void _checkForAddedOrRemovedJoysticks();
    void _activeVehicleChanged(Vehicle* activeVehicle);
    void _setActiveJoystickByName(const QString& name);

    // SDL event handlers (called via QMetaObject::invokeMethod from sdlEventWatcher)
    void _handleUpdateComplete(int instanceId);
    void _handleBatteryUpdated(int instanceId);
    void _handleGamepadRemapped(int instanceId);
    void _handleTouchpadEvent(int instanceId, int touchpad, int finger, bool down, float x, float y, float pressure);
    void _handleSensorUpdate(int instanceId, int sensor, float x, float y, float z);

private:
    void _setActiveJoystickFromSettings();
    void _setActiveJoystick(Joystick* joystick);
    bool _joystickEnabledForVehicle(Vehicle* vehicle) const;
    void _setJoystickEnabledForVehicle(Vehicle* vehicle, bool enabled);
    Joystick* _findJoystickByInstanceId(int instanceId);
    void _updatePollingTimer();
    /// Recreates the joystick when its raw-joystick setting changes the effective mode,
    /// since the axis layout changes and any stored calibration becomes invalid
    void _handleRawJoystickModeChanged(Joystick* joystick);

    struct CommandAction_t
    {
        QString name;
        QString type;
        QString command;
        QString method;
        QString url;
        QString headers;
        QString body;
        bool insecure = false;
    };

    static CommandAction_t _commandActionFromMap(const QVariantMap& map);
    static QVariantMap _commandActionToMap(const CommandAction_t& commandAction);
    void _runShellCommand(const CommandAction_t& commandAction);
    void _runRestCommand(const CommandAction_t& commandAction);
    void _loadCommandActions();
    void _saveCommandActions();

    QList<CommandAction_t> _commandActions;
    QNetworkAccessManager* _networkAccessManager = nullptr;

    JoystickManagerSettings* _joystickManagerSettings = nullptr;
    Joystick* _activeJoystick = nullptr;
    QMap<QString, Joystick*> _name2JoystickMap;
    QTimer _pollTimer;
};
