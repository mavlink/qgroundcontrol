#pragma once

#include <QtCore/QObject>
#include <QtCore/QVariant>
#include <QtQmlIntegration/QtQmlIntegration>

#include "QmlObjectListModel.h"
#include "FactPanelController.h"

/// \brief MVC Controller for AirframeComponent.qml.
///
class AirframeComponentController : public FactPanelController
{
    Q_OBJECT
    QML_ELEMENT

public:
    AirframeComponentController(void);
    ~AirframeComponentController();

    // clang-format off
    Q_PROPERTY(QVariantList airframeTypes       MEMBER _airframeTypes       CONSTANT)
    Q_PROPERTY(QString      currentAirframeType MEMBER _currentAirframeType CONSTANT)
    Q_PROPERTY(QString      currentVehicleName  MEMBER _currentVehicleName  CONSTANT)
    Q_PROPERTY(int          currentAutostartId  MEMBER _currentAutostartId  CONSTANT)

    Q_PROPERTY(bool showCustomConfigPanel MEMBER _showCustomConfigPanel NOTIFY showCustomConfigPanelChanged)
    Q_PROPERTY(int  autostartId           MEMBER _autostartId           NOTIFY autostartIdChanged)
    // clang-format on

    Q_INVOKABLE void changeAutostart(void);

    int currentAirframeIndex(void);
    void setCurrentAirframeIndex(int newIndex);

signals:
    void autostartIdChanged(int newAutostartId);
    void showCustomConfigPanelChanged(bool show);

private slots:
    void _waitParamWriteSignal(QVariant value);
    void _rebootAfterStackUnwind(void);

private:
    static bool _typesRegistered;

    QVariantList    _airframeTypes;
    QString         _currentAirframeType;
    QString         _currentVehicleName;
    int _currentAutostartId;
    int             _autostartId;
    bool            _showCustomConfigPanel;
    int             _waitParamWriteSignalCount;
};

class Airframe : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("")

public:
    Airframe(const QString& name, int autostartId, QObject* parent = nullptr);
    ~Airframe();

    // clang-format off
    Q_PROPERTY(QString text        MEMBER _name        CONSTANT)
    Q_PROPERTY(int     autostartId MEMBER _autostartId CONSTANT)
    // clang-format on

private:
    QString _name;
    int     _autostartId;
};

class AirframeType : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("")

public:
    AirframeType(const QString& name, const QString& imageResource, const QString& category, QObject* parent = nullptr);
    ~AirframeType();

    // clang-format off
    Q_PROPERTY(QString      name          MEMBER _name          CONSTANT)
    Q_PROPERTY(QString      imageResource MEMBER _imageResource CONSTANT)
    Q_PROPERTY(QString      category      MEMBER _category      CONSTANT)
    Q_PROPERTY(QVariantList airframes     MEMBER _airframes     CONSTANT)
    // clang-format on

    void addAirframe(const QString& name, int autostartId);

private:
    QString         _name;
    QString         _imageResource;
    QString _category;
    QVariantList    _airframes;
};
