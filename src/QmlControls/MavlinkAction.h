#pragma once

#include "MAVLinkEnums.h"

#include <QtCore/QObject>
#include <QtQmlIntegration/QtQmlIntegration>

class Vehicle;

class MavlinkAction: public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_MOC_INCLUDE("Vehicle.h")

    // clang-format off
    Q_PROPERTY(QString label       READ label       CONSTANT)
    Q_PROPERTY(QString description READ description CONSTANT)
    // clang-format on

public:
    explicit MavlinkAction(QObject *parent = nullptr);
    MavlinkAction(
        const QString &label,
        const QString &description,
        MAV_CMD mavCmd,
        MAV_COMPONENT compId,
        float param1,
        float param2,
        float param3,
        float param4,
        float param5,
        float param6,
        float param7,
        QObject *parent = nullptr
    );
    ~MavlinkAction();

    Q_INVOKABLE void sendTo(Vehicle *vehicle);

    const QString &label() const { return _label; }
    const QString &description() const { return _description; }

private:
    const QString _label;
    const QString _description;
    const MAV_CMD _mavCmd = MAV_CMD_ENUM_END;
    const MAV_COMPONENT _compId = MAV_COMPONENT_ENUM_END;
    const float _params[7]{};
};
