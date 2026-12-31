#pragma once

#include <functional>
#include <memory>

#include <QtCore/QDeadlineTimer>
#include <QtCore/QList>
#include <QtCore/QStringList>
#include <QtCore/QVariantMap>

#include "LinkConfiguration.h"
#include "LinkInterface.h"
#include "MAVLinkChannelPool.h"
#include "QGCMutex.h"

class AutoConnectSettings;
class LogReplayLink;
class MAVLinkProtocol;
class QmlObjectListModel;
class QTimer;
class SerialAutoConnect;
class SigningKeyStore;
class UDPConfiguration;

/// @brief Manage communication links
///        The Link Manager organizes the physical Links. It can manage arbitrary
///        links and takes care of connecting them as well assigning the correct
///        protocol instance to transport the link data into the application.
///
class LinkManager : public QObject
{
    Q_OBJECT
    Q_MOC_INCLUDE("QmlObjectListModel.h")
    Q_MOC_INCLUDE("LogReplayLink.h")

    // clang-format off
    Q_PROPERTY(QmlObjectListModel* linkConfigurations READ _qmlLinkConfigurations CONSTANT)
    Q_PROPERTY(QStringList         linkTypeStrings    READ linkTypeStrings        CONSTANT)

    Q_PROPERTY(bool isBluetoothAvailable            READ isBluetoothAvailable            NOTIFY isBluetoothAvailableChanged)
    Q_PROPERTY(bool mavlinkSupportForwardingEnabled READ mavlinkSupportForwardingEnabled NOTIFY mavlinkSupportForwardingEnabledChanged)
    // clang-format on

    friend class LinkManagerTest;

public:
    explicit LinkManager(QObject* parent = nullptr);
    ~LinkManager();

    static LinkManager* instance();

    struct VehicleServices
    {
        SigningKeyStore& (*signingKeys)() = nullptr;
        bool (*hasActiveVehicle)() = nullptr;
        bool (*hasVehicles)() = nullptr;
    };

    /// Install before connecting links. The signing store is opened only when a link needs a channel.
    void setVehicleServices(VehicleServices services) { _vehicleServices = services; }

    void init();
    /// From now on looks for links to connect by itself: serial devices and the UDP link, as set in AutoConnectSettings.
    void startAutoConnect();

    /// Create/Edit Link Configuration
    Q_INVOKABLE LinkConfiguration* createConfiguration(int type, const QString& name);
    Q_INVOKABLE LinkConfiguration* startConfigurationEditing(LinkConfiguration* config);
    Q_INVOKABLE void cancelConfigurationEditing(LinkConfiguration* config) const { delete config; }
    Q_INVOKABLE void endConfigurationEditing(LinkConfiguration* config, LinkConfiguration* editedConfig);
    Q_INVOKABLE void endCreateConfiguration(LinkConfiguration* config);
    Q_INVOKABLE void removeConfiguration(LinkConfiguration* config);
    /// This should only be used by Qml code
    Q_INVOKABLE void createConnectedLink(const LinkConfiguration* config);
    Q_INVOKABLE void disconnectLink(LinkInterface* link);
    /// Stop a link and suppress auto-reconnect, working whether or not a live link currently exists.
    Q_INVOKABLE void disconnectLinkConfiguration(LinkConfiguration* config);
    Q_INVOKABLE void createMavlinkForwardingSupportLink();
    /// Called to signal app shutdown. Disconnects all links while turning off auto-connect.
    Q_INVOKABLE void shutdown();
    Q_INVOKABLE LogReplayLink* startLogReplay(const QString& logFile);

    QList<SharedLinkInterfacePtr> links();
    QStringList linkTypeStrings() const;
    bool mavlinkSupportForwardingEnabled() const { return _mavlinkSupportForwardingEnabled; }

    void loadLinkConfigurationList();
    void saveLinkConfigurationList();

    /// Sets the flag to suspend the all new connections
    ///     @param reason User visible reason to suspend connections
    void setConnectionsSuspended(const QString& reason)
    {
        _connectionsSuspended = true;
        _connectionsSuspendedReason = reason;
    }

    /// Sets the flag to allow new connections to be made
    void setConnectionsAllowed() { _connectionsSuspended = false; }

    bool connectionsSuspended() const { return _connectionsSuspended; }

    /// Creates, connects (and adds) a link  based on the given configuration instance.
    bool createConnectedLink(SharedLinkConfigurationPtr& config);

    /// Returns pointer to the mavlink forwarding link, or nullptr if it does not exist
    SharedLinkInterfacePtr mavlinkForwardingLink();

    /// Returns pointer to the mavlink support forwarding link, or nullptr if it does not exist
    SharedLinkInterfacePtr mavlinkForwardingSupportLink();

    void disconnectAll();

    /// Allocates a mavlink channel for use
    ///     @return Mavlink channel index, invalidMavlinkChannel() for no channels available
    uint8_t allocateMavlinkChannel() { return _channels.allocate(); }
    void freeMavlinkChannel(uint8_t channel) { _channels.release(channel); }

    /// If you are going to hold a reference to a LinkInterface* in your object you must reference count it
    /// by using this method to get access to the shared pointer.
    SharedLinkInterfacePtr sharedLinkInterfacePointerForLink(const LinkInterface* link);

    bool containsLink(const LinkInterface* link);

    SharedLinkConfigurationPtr addConfiguration(LinkConfiguration* config);
    bool containsConfiguration(const QString& name) const;

    void startAutoConnectedLinks();

    static bool isBluetoothAvailable();

    static bool isLinkUSBDirect(const LinkInterface* link);

    static constexpr uint8_t invalidMavlinkChannel() { return MAVLinkChannelPool::InvalidChannel; }

signals:
    void mavlinkSupportForwardingEnabledChanged();
    void isBluetoothAvailableChanged();

private slots:
    void _linkConnected();
    void _linkDisconnected();
    void _communicationError(const QString& title, const QString& error);

private:
    static void _reportCommunicationError(const LinkConfiguration* config, const QString& title, const QString& error);
    QmlObjectListModel* _qmlLinkConfigurations();
    /// If all new connections should be suspended a message is displayed to the user and true is returned;
    bool _connectionsSuspendedMsg() const;
    void _updateAutoConnectLinks();
    void _removeConfiguration(const LinkConfiguration* config);
    void _addUDPAutoConnectLink();
    void _addMAVLinkForwardingLink();
    void _reconnectAutoConnectLinks();
    /// (Re)connects a timer-driven dynamic UDP link, reusing its config so reconnect backoff applies
    void _retryDynamicUdpLink(const QString& name, const std::function<void(UDPConfiguration&)>& configure);
    SharedLinkConfigurationPtr _findDynamicUdpConfiguration(const QString& name) const;

    QTimer* _portListTimer = nullptr;
    QmlObjectListModel* _qmlConfigurations = nullptr;
    AutoConnectSettings* _autoConnectSettings = nullptr;

    bool _configUpdateSuspended = false;  ///< true: stop updating configuration list
    bool _configurationsLoaded = false;   ///< true: Link configurations have been loaded
    bool _connectionsSuspended = false;   ///< true: all new connections should not be allowed
    bool _mavlinkSupportForwardingEnabled = false;
    MAVLinkChannelPool& _channels;
    VehicleServices _vehicleServices;
    QString _connectionsSuspendedReason;  ///< User visible reason for suspension

    QGCMutex _linksMutex;                 ///< Protects _rgLinks access from multiple threads
    QList<SharedLinkInterfacePtr> _rgLinks QGC_GUARDED_BY(_linksMutex);
    QList<SharedLinkConfigurationPtr> _rgLinkConfigs;
    QList<QVariantMap> _unavailableLinkSettings;

    static constexpr const char* _defaultUDPLinkName = "UDP Link (AutoConnect)";
    static constexpr const char* _mavlinkForwardingLinkName = "MAVLink Forwarding Link";
    static constexpr const char* _mavlinkForwardingSupportLinkName = "MAVLink Support Forwarding Link";

    static constexpr int _autoconnectUpdateTimerMSecs = 1000;
#ifndef QGC_NO_SERIAL_LINK
private:
    // clang-format off
    Q_PROPERTY(QStringList serialBaudRates READ serialBaudRates CONSTANT)

    Q_PROPERTY(QStringList serialPortStrings READ serialPortStrings NOTIFY commPortStringsChanged)
    Q_PROPERTY(QStringList serialPorts       READ serialPorts       NOTIFY commPortsChanged)
    Q_PROPERTY(QStringList serialPortLinks   READ serialPortLinks   NOTIFY commPortsChanged)
    // clang-format on

public:
    static QStringList serialBaudRates();
    QStringList serialPortStrings();
    QStringList serialPorts();

    /// Paths that name a listed serial port for good, such as the links in /dev/serial/by-id on Linux. A port's
    /// ttyACMn name can change each time it is plugged in.
    QStringList serialPortLinks() const { return _commPortLinkList; }

    /// The first of serialPortLinks() that leads to the serial port of this name; empty when none does.
    Q_INVOKABLE QString serialPortLinkTo(const QString& portName) const;
    /// Whether the serial port of this name can be set to hardware flow control. A port that is not listed is
    /// taken for one that can.
    Q_INVOKABLE bool serialPortHasFlowControl(const QString& portName) const;

signals:
    void commPortStringsChanged();
    void commPortsChanged();

private:
    void _updateSerialPorts();
    /// If the configuration's serial port is in use, a message is displayed to the user and true is returned.
    bool _serialPortInUseMsg(const LinkConfiguration& config);
    /// Has a saved serial configuration take the persistent name of its port, and returns whether that gave it
    /// another port name. On Android that name outlasts a replug only once the user has let QGC open the
    /// device, which may be after the port was chosen for the configuration.
    bool _usePersistentPortName(LinkConfiguration* config);
    /// Asks the user for the permission that the configuration's serial port still needs, which is that of its
    /// USB device on Android and none elsewhere, and returns whether it did. The link is then connected once the
    /// user has granted it, not now.
    bool _awaitUsbPermission(const SharedLinkConfigurationPtr& config);
    void _connectLinkAwaitingUsbPermission();
    std::weak_ptr<LinkConfiguration> _configAwaitingUsbPermission;
    QDeadlineTimer _usbPermissionDeadline;
    std::unique_ptr<SerialAutoConnect> _serialAutoConnect;
    QStringList _commPortList;
    QStringList _commPortDisplayList;
    QStringList _commPortLinkList;
#endif  // QGC_NO_SERIAL_LINK
};
