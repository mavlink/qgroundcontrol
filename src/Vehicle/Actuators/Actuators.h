#pragma once

#include <QtCore/QJsonDocument>
#include <QtCore/QMap>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QStringList>

#include "ActuatorOutputs.h"
#include "ActuatorTesting.h"
#include "Mixer.h"
#include "MotorAssignment.h"

class Vehicle;

class Actuators : public QObject
{
    Q_OBJECT
public:
    Actuators(QObject* parent, Vehicle* vehicle);
    ~Actuators() = default;

    // clang-format off
    Q_PROPERTY(bool                           isMultirotor READ isMultirotor CONSTANT)
    Q_PROPERTY(ActuatorTesting::ActuatorTest* actuatorTest READ actuatorTest CONSTANT)
    Q_PROPERTY(Mixer::Mixers*                 mixer        READ mixer        CONSTANT)

    Q_PROPERTY(QmlObjectListModel*              actuatorOutputs           READ actuatorOutputs           NOTIFY actuatorOutputsChanged)
    Q_PROPERTY(QmlObjectListModel*              actuatorActions           READ actuatorActions           NOTIFY actuatorActionsChanged)
    Q_PROPERTY(bool                             imageRefreshFlag          READ imageRefreshFlag          NOTIFY imageRefreshFlagChanged)
    Q_PROPERTY(bool                             hasUnsetRequiredFunctions READ hasUnsetRequiredFunctions NOTIFY hasUnsetRequiredFunctionsChanged)
    Q_PROPERTY(bool                             motorAssignmentActive     READ motorAssignmentActive     NOTIFY motorAssignmentActiveChanged)
    Q_PROPERTY(bool                             motorAssignmentEnabled    READ motorAssignmentEnabled    NOTIFY motorAssignmentEnabledChanged)
    Q_PROPERTY(QString                          motorAssignmentMessage    READ motorAssignmentMessage    NOTIFY motorAssignmentMessageChanged)
    Q_PROPERTY(ActuatorOutputs::ActuatorOutput* selectedActuatorOutput    READ selectedActuatorOutput    NOTIFY selectedActuatorOutputChanged)
    // clang-format on

    Q_INVOKABLE void imageClicked(QSizeF displaySize, float x, float y);

    Q_INVOKABLE void selectActuatorOutput(int index);

    /**
     * Load already-parsed JSON metadata (json_file is used for error reporting only)
     */
    void load(const QString& json_file, const QJsonDocument& metadata);

    /**
     * Initialize the loaded metadata. Call this after all vehicle parameters are loaded.
     */
    void init();

    QmlObjectListModel* actuatorOutputs() { return _actuatorOutputs; }
    ActuatorOutputs::ActuatorOutput* selectedActuatorOutput() const;

    ActuatorTesting::ActuatorTest* actuatorTest() { return &_actuatorTest; }

    bool isMultirotor() const;

    bool imageRefreshFlag() const { return _imageRefreshFlag; }

    Mixer::Mixers* mixer() { return &_mixer; }

    bool hasUnsetRequiredFunctions() const { return _hasUnsetRequiredFunctions; }

    /// Labels of the output channels each assigned output function (e.g. Motor 1) is set on, by function
    QMap<int, QStringList> channelsByFunction() const;

    bool showUi() const;
    bool isInitialized() const { return _init; }
    const QString& initializationError() const { return _initError; }

    QmlObjectListModel* actuatorActions() { return _actuatorActions; }

    Q_INVOKABLE bool initMotorAssignment();
    Q_INVOKABLE void startMotorAssignment();
    Q_INVOKABLE void spinCurrentMotor() { _motorAssignment.spinCurrentMotor(); }
    Q_INVOKABLE void abortMotorAssignment();
    bool motorAssignmentActive() const { return _motorAssignment.active(); }
    bool motorAssignmentEnabled() const { return _motorAssignmentEnabled; }
    const QString& motorAssignmentMessage() const { return _motorAssignment.message(); }

public slots:
    void parametersChanged();

signals:
    void actuatorOutputsChanged();
    void selectedActuatorOutputChanged();
    void imageRefreshFlagChanged();
    void hasUnsetRequiredFunctionsChanged();
    void motorAssignmentActiveChanged();
    void motorAssignmentEnabledChanged();
    void motorAssignmentMessageChanged();
    void actuatorActionsChanged();

private slots:
    void updateGeometryImage();

private:
    bool parseJson(const QJsonDocument& json);

    void updateActuatorActions();

    void subscribeFact(Fact* fact);

    Fact* getFact(const QString& paramName);

    void highlightActuators(bool highlight);

    void updateFunctionMetadata();

    QSet<Fact*> _subscribedFacts{};
    QJsonDocument _jsonMetadata;
    bool _init{false};
    QString _initError;
    Condition _showUi;
    QmlObjectListModel* _actuatorOutputs = new QmlObjectListModel(this);  ///< list of ActuatorOutputs::ActuatorOutput*
    QmlObjectListModel* _actuatorActions = new QmlObjectListModel(this);  ///< list of ActuatorActionGroup*
    ActuatorTesting::ActuatorTest _actuatorTest;
    Mixer::Mixers _mixer;
    MotorAssignment _motorAssignment;
    bool _motorAssignmentEnabled{false};
    bool _hasUnsetRequiredFunctions{false};
    bool _imageRefreshFlag{false};  ///< indicator to QML to reload the image
    int _selectedActuatorOutput{0};
    Vehicle* _vehicle{nullptr};
    QMap<int, QString> _usedMixerLabels;
};
