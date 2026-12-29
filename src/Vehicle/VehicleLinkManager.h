#pragma once

#include <optional>

#include <QtCore/QObject>
#include <QtQmlIntegration/qqmlintegration.h>

#include "LinkConfiguration.h"
#include "LinkInterface.h"
#include "MAVLinkMessageType.h"
#include "ScheduledTask.h"

class Vehicle;

class VehicleLinkManager : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("")
    Q_MOC_INCLUDE("Vehicle.h")

    // clang-format off
    Q_PROPERTY(QString     primaryLinkName          READ   primaryLinkName          WRITE setPrimaryLinkByName        NOTIFY primaryLinkChanged)
    Q_PROPERTY(QStringList linkNames                READ   linkNames                                                  NOTIFY linkNamesChanged)
    Q_PROPERTY(QStringList linkStatuses             READ   linkStatuses                                               NOTIFY linkStatusesChanged)
    Q_PROPERTY(bool        communicationLost        READ   communicationLost                                          NOTIFY communicationLostChanged)
    Q_PROPERTY(bool        communicationLostEnabled READ   communicationLostEnabled WRITE setCommunicationLostEnabled NOTIFY communicationLostEnabledChanged)
    Q_PROPERTY(bool        autoDisconnect           MEMBER _autoDisconnect                                            NOTIFY autoDisconnectChanged)

    Q_PROPERTY(LinkConfiguration* primaryLinkConfiguration READ primaryLinkConfiguration NOTIFY primaryLinkChanged FINAL)
    // clang-format on

    friend class Vehicle;

public:
    VehicleLinkManager(Vehicle* vehicle);
    ~VehicleLinkManager();

    void mavlinkMessageReceived(LinkInterface* link, const mavlink_message_t& message);
    bool containsLink(LinkInterface* link);
    WeakLinkInterfacePtr primaryLink() const { return _primaryLink; }
    LinkConfiguration* primaryLinkConfiguration() const;
    QString primaryLinkName() const;
    QStringList linkNames() const;
    QStringList linkStatuses() const;
    bool communicationLost() const { return _communicationLost; }
    bool communicationLostEnabled() const { return _communicationLostEnabled; }
    void setPrimaryLinkByName(const QString& name);
    void setCommunicationLostEnabled(bool communicationLostEnabled);
    void closeVehicle();

    /// Start a fresh observation period on the new clock. The scheduler must share this object's thread and outlive it.
    void setScheduler(RuntimeScheduler& scheduler);

signals:
    void primaryLinkChanged();
    void allLinksRemoved(Vehicle* vehicle);
    void communicationLostChanged(bool communicationLost);
    void communicationLostEnabledChanged(bool communicationLostEnabled);
    void linkNamesChanged();
    void linkStatusesChanged();
    void autoDisconnectChanged(bool autoDisconnect);

private:
    void _startCommLostCheck();
    void _commLostCheck();
    int _containsLinkIndex(const LinkInterface* link);
    void _addLink(LinkInterface* link);
    void _removeLink(LinkInterface* link);
    void _linkDisconnected();
    bool _updatePrimaryLink();
    SharedLinkInterfacePtr _bestActivePrimaryLink();
    void _commRegainedOnLink(LinkInterface* link);

    struct LinkInfo_t
    {
        SharedLinkInterfacePtr link;
        bool commLost = false;
        qint64 lastMessageMs = 0;
    };

    Vehicle* _vehicle = nullptr;
    RuntimeScheduler* _scheduler = nullptr;
    std::optional<ScheduledTask> _commLostCheckTask;
    QList<LinkInfo_t> _rgLinkInfo;
    WeakLinkInterfacePtr _primaryLink;
    bool _communicationLost = false;
    bool _communicationLostEnabled = true;
    bool _autoDisconnect = false;  ///< true: Automatically disconnect vehicle when last connection goes away or lost heartbeat
    bool _allLinksRemovedSignalledByCloseVehicle = false;
};
