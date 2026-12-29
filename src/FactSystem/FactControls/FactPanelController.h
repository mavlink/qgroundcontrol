#pragma once

#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QStringList>
#include <QtCore/QTimer>
#include <QtQmlIntegration/qqmlintegration.h>

class Vehicle;
class Fact;
class ParameterManager;

/// \brief Used for handling missing Facts from C++ code.
///
class FactPanelController : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_MOC_INCLUDE("Vehicle.h")
    Q_MOC_INCLUDE("Fact.h")

    // clang-format off
    Q_PROPERTY(Vehicle* vehicle MEMBER _vehicle CONSTANT)

    /// Set by pages that mark reboot-required settings themselves. Suppresses the vehicle reboot notice until cleared
    /// or the controller is destroyed.
    Q_PROPERTY(bool suppressRebootMessage READ suppressRebootMessage WRITE setSuppressRebootMessage NOTIFY suppressRebootMessageChanged)
    // clang-format on

public:
    explicit FactPanelController(QObject* parent = nullptr);
    virtual ~FactPanelController();

    Q_INVOKABLE Fact* getParameterFact(int componentId, const QString& name, bool reportMissing = true) const;
    Q_INVOKABLE bool parameterExists(int componentId, const QString& name) const;

    /// Queries the vehicle for parameters which were not available on initial download but should be available now.
    /// Signals missingParametersAvailable when done. Only works for MAV_COMP_ID_AUTOPILOT1 parameters.
    Q_INVOKABLE void getMissingParameters(const QStringList& rgNames);

    bool suppressRebootMessage() const { return _rebootMessageSuppressedBy != nullptr; }

    void setSuppressRebootMessage(bool suppress);

signals:
    void missingParametersAvailable();
    void suppressRebootMessageChanged();

protected:
    /// Checks for existence of the specified parameters
    ///     @return true: all parameters exists, false: parameters missing and reported
    bool _allParametersExists(int componentId, const QStringList& names) const;

    /// Report a missing parameter
    void _reportMissingParameter(int componentId, const QString& name) const;

    Vehicle* _vehicle = nullptr;

private slots:
    void _checkForMissingParameters();

private:
    QStringList _missingParameterWaitList;
    QTimer _missingParametersTimer;
    QPointer<ParameterManager> _rebootMessageSuppressedBy;
};
