#include "LinkManager.h"

#include "AppMessages.h"
#include "AutoConnectSettings.h"
#include "BluetoothConfiguration.h"
#include "BluetoothDeviceReservation.h"
#include "BluetoothLink.h"
#include "LogReplayLink.h"
#include "MAVLinkProtocol.h"
#include "MavlinkSettings.h"
#include "QGCLoggingCategory.h"
#include "QmlObjectListModel.h"
#include "SettingsManager.h"
#include "TCPLink.h"
#include "UDPLink.h"

#ifndef QGC_NO_SERIAL_LINK
#include "SerialAutoConnect.h"
#include "SerialLink.h"
#include "SerialPortManager.h"
#ifdef Q_OS_ANDROID
#include "AndroidSerialAccess.h"
#include "AppSettings.h"
#endif
#endif

#ifdef QGC_ENABLE_MOCKLINK
#include "MockLink.h"
#endif

#include <algorithm>
#include <chrono>
#include <utility>

#include <QtCore/QApplicationStatic>
#include <QtCore/QMetaEnum>
#include <QtCore/QTimer>

QGC_LOGGING_CATEGORY(LinkManagerLog, "Comms.LinkManager")
QGC_LOGGING_CATEGORY(LinkManagerVerboseLog, "Comms.LinkManager:verbose")

// MAVLink channel state is process-wide, including when multiple managers exist.
Q_APPLICATION_STATIC(MAVLinkChannelPool, _mavlinkChannels);
Q_APPLICATION_STATIC(LinkManager, _linkManagerInstance);

LinkManager::LinkManager(QObject* parent)
    : QObject(parent)
    , _portListTimer(new QTimer(this))
    , _qmlConfigurations(new QmlObjectListModel(this))
    , _channels(*_mavlinkChannels)
{
    qCDebug(LinkManagerLog) << this;

    (void) qRegisterMetaType<QAbstractSocket::SocketError>("QAbstractSocket::SocketError");
    (void) qRegisterMetaType<LinkInterface*>("LinkInterface*");
#ifndef QGC_NO_SERIAL_LINK
    (void) qRegisterMetaType<QGCSerialPortInfo>("QGCSerialPortInfo");
    (void) connect(SerialPortManager::instance(), &SerialPortManager::portsEnumerated, this, &LinkManager::_updateSerialPorts);
    // On Android the user's answer to a request for USB permission starts a scan of the ports.
    (void) connect(SerialPortManager::instance(), &SerialPortManager::portsEnumerated, this, &LinkManager::_connectLinkAwaitingUsbPermission);
#endif
}

LinkManager::~LinkManager()
{
    qCDebug(LinkManagerLog) << this;
}

LinkManager* LinkManager::instance()
{
    return _linkManagerInstance();
}

void LinkManager::init()
{
    _autoConnectSettings = SettingsManager::instance()->autoConnectSettings();

#ifndef QGC_NO_SERIAL_LINK
#ifdef Q_OS_ANDROID
    Fact* const usePosixSerial = SettingsManager::instance()->appSettings()->androidUsePosixSerial();
    AndroidSerialAccess::setUsePosixSerial(usePosixSerial->rawValue().toBool());
    // The setting applies at once. Turning it off takes the device nodes off the port list, which closes a link
    // or a GPS receiver that has one open, as when its device is unplugged.
    (void) connect(usePosixSerial, &Fact::rawValueChanged, this, [](const QVariant& value) {
        AndroidSerialAccess::setUsePosixSerial(value.toBool());
        SerialPortManager::instance()->rescan();
    });
#endif
    if (!_serialAutoConnect) {
        _serialAutoConnect = std::make_unique<SerialAutoConnect>(*SerialPortManager::instance(), [this](SharedLinkConfigurationPtr& config) { createConnectedLink(config); });
    }
#endif
}

void LinkManager::startAutoConnect()
{
    (void) connect(_portListTimer, &QTimer::timeout, this, &LinkManager::_updateAutoConnectLinks, Qt::UniqueConnection);
    _portListTimer->start(_autoconnectUpdateTimerMSecs);  // timeout must be long enough to get past bootloader on second pass
}

QList<SharedLinkInterfacePtr> LinkManager::links()
{
    QGCMutexLocker locker(_linksMutex);
    return _rgLinks;
}

QmlObjectListModel* LinkManager::_qmlLinkConfigurations()
{
    return _qmlConfigurations;
}

void LinkManager::createConnectedLink(const LinkConfiguration* config)
{
    for (SharedLinkConfigurationPtr& sharedConfig : _rgLinkConfigs) {
        if (sharedConfig.get() == config) {
            const auto* bluetooth = qobject_cast<const BluetoothConfiguration*>(sharedConfig.get());
            if (bluetooth && BluetoothDeviceReservation::inUse(bluetooth->device().address())) {
                QGC::showAppMessage(tr("Cannot connect '%1'. The Bluetooth device is in use. Disconnect the other link or GNSS receiver first.").arg(config->name()));
                return;
            }
            sharedConfig->setAutoConnectStarted(true);
            sharedConfig->resetReconnectBackoff();
#ifndef QGC_NO_SERIAL_LINK
            if (_serialPortInUseMsg(*sharedConfig)) {
                continue;
            }
            if (_awaitUsbPermission(sharedConfig)) {
                continue;
            }
#endif
            createConnectedLink(sharedConfig);
        }
    }
}

void LinkManager::disconnectLink(LinkInterface* link)
{
    if (!link) {
        return;
    }

    const SharedLinkConfigurationPtr config = link->linkConfiguration();
    if (config) {
        config->setSuppressAutoReconnect(true);
    }

    link->disconnect();
}

#ifndef QGC_NO_SERIAL_LINK
bool LinkManager::_serialPortInUseMsg(const LinkConfiguration& config)
{
    const auto* serialConfig = qobject_cast<const SerialConfiguration*>(&config);
    const QString port = serialConfig ? serialConfig->portName().trimmed() : QString();
    if (port.isEmpty() || SerialPortManager::instance()->canReservePort(port)) {
        return false;
    }

    // A link that has the port can be named for the user to disconnect. What else reserves a port, as the GPS
    // does, is named if it said what it is.
    const QList<SharedLinkInterfacePtr> currentLinks = links();
    for (const SharedLinkInterfacePtr& link : currentLinks) {
        const SharedLinkConfigurationPtr linkConfig = link->linkConfiguration();
        const auto* linkSerialConfig = qobject_cast<const SerialConfiguration*>(linkConfig.get());
        if (!linkSerialConfig) {
            continue;
        }
        if (SerialPortManager::instance()->isSamePort(linkSerialConfig->portName(), port)) {
            // Said in so many words: a link that was connected automatically is named after what QGC takes the
            // device for, which the user may not know it by.
            QGC::showAppMessage(tr("Cannot connect '%1': its serial port is already open as the link '%2'. Disconnect that link first.").arg(config.name(), linkConfig->name()));
            return true;
        }
    }

    const QString owner = SerialPortManager::instance()->reservationOwner(port);
    if (owner.isEmpty()) {
        QGC::showAppMessage(tr("Cannot connect '%1': the serial port is in use.").arg(config.name()));
    } else {
        //: %2 is what has the port open, such as "the GPS receiver"
        QGC::showAppMessage(tr("Cannot connect '%1': the serial port is in use by %2.").arg(config.name(), owner));
    }
    return true;
}

bool LinkManager::_awaitUsbPermission(const SharedLinkConfigurationPtr& config)
{
    // The user asked for this connection, so they are asked again for a USB device that they have denied QGC:
    // opening the port asks only once for each time the device is attached. The port cannot be opened until
    // they answer, so the link is connected once they have allowed it.
    const auto* serialConfig = qobject_cast<const SerialConfiguration*>(config.get());
    if (!serialConfig || !SerialPortManager::instance()->requestAccess(serialConfig->portName())) {
        // A link that waits for its permission goes on waiting: this connection has nothing to ask for.
        return false;
    }

    qCDebug(LinkManagerLog) << "Connecting" << config->name() << "once the user allows its USB device";
    // As when a link is connected at once: the user wants this link, whatever they stopped before.
    config->setSuppressAutoReconnect(false);
    _configAwaitingUsbPermission = config;
    // A permission that the user grants later than this, by other means, connects nothing by itself.
    _usbPermissionDeadline.setRemainingTime(std::chrono::minutes(1));
    return true;
}

void LinkManager::_connectLinkAwaitingUsbPermission()
{
    SharedLinkConfigurationPtr config = _configAwaitingUsbPermission.lock();
    if (!config) {
        return;
    }
    if (_usbPermissionDeadline.hasExpired()) {
        _configAwaitingUsbPermission.reset();
        return;
    }

    const auto* serialConfig = qobject_cast<const SerialConfiguration*>(config.get());
    if (serialConfig && SerialPortManager::instance()->accessDenied(serialConfig->portName())) {
        // The user has answered, so nothing is left to wait for. They are told only of a link that they still want.
        qCDebug(LinkManagerLog) << "USB device refused, not connecting" << config->name();
        _configAwaitingUsbPermission.reset();
        if (!config->link() && !config->suppressAutoReconnect()) {
            QGC::showAppMessage(tr("Cannot connect '%1': USB permission was denied.").arg(config->name()));
        }
        return;
    }
    if (_connectionsSuspended || !serialConfig || !SerialPortManager::instance()->hasAccess(serialConfig->portName())) {
        return;
    }

    // Not if the link was connected or stopped by other means since the user asked for it.
    if (!config->link() && !config->suppressAutoReconnect()) {
        qCDebug(LinkManagerLog) << "USB device allowed, connecting" << config->name();
        if (!createConnectedLink(config)) {
            // An automatic connection may be trying the port at this moment. The next scan tries again.
            return;
        }
    }
    _configAwaitingUsbPermission.reset();
}
#endif

void LinkManager::disconnectLinkConfiguration(LinkConfiguration* config)
{
    if (!config) {
        return;
    }

    config->setSuppressAutoReconnect(true);

    if (LinkInterface* const link = config->link()) {
        link->disconnect();
    }
}

bool LinkManager::createConnectedLink(SharedLinkConfigurationPtr& config)
{
    if (!_vehicleServices.signingKeys) {
        qCWarning(LinkManagerLog) << "No signing key store configured";
        return false;
    }

    config->setSuppressAutoReconnect(false);

    SharedLinkInterfacePtr link = nullptr;

    switch (config->type()) {
#ifndef QGC_NO_SERIAL_LINK
    case LinkConfiguration::TypeSerial: {
        const auto* serialConfig = qobject_cast<const SerialConfiguration*>(config.get());
        if (!serialConfig) {
            return false;
        }
        auto reservation = SerialPortManager::instance()->reservePort(serialConfig->portName());
        if (!reservation) {
            qCDebug(LinkManagerLog) << "Serial port is already reserved:" << serialConfig->portName();
            return false;
        }
        link = std::make_shared<SerialLink>(config, std::move(reservation));
        break;
    }
#endif
    case LinkConfiguration::TypeUdp:
        link = std::make_shared<UDPLink>(config);
        break;
    case LinkConfiguration::TypeTcp:
        link = std::make_shared<TCPLink>(config);
        break;
    case LinkConfiguration::TypeBluetooth: {
        const auto* bluetooth = qobject_cast<const BluetoothConfiguration*>(config.get());
        if (!bluetooth) {
            return false;
        }
        const QBluetoothAddress address = bluetooth->device().address();
        // Some platforms identify BLE peripherals only by UUID. They cannot be Classic GNSS endpoints.
        auto reservation = BluetoothDeviceReservation::acquire(address);
        if (!address.isNull() && !reservation) {
            return false;
        }
        link = std::make_shared<BluetoothLink>(config, std::move(reservation));
        break;
    }
    case LinkConfiguration::TypeLogReplay:
        if (_vehicleServices.hasActiveVehicle && _vehicleServices.hasActiveVehicle()) {
            const QString reason = LogReplayWorker::tr("You must close all connections prior to replaying a log.");
            _reportCommunicationError(config.get(), LogReplayLink::tr("Log Replay Link Error"), LogReplayLink::tr("Link: %1, %2.").arg(config->name(), reason));
            return false;
        }
        link = std::make_shared<LogReplayLink>(config);
        break;
#ifdef QGC_ENABLE_MOCKLINK
    case LinkConfiguration::TypeMock:
        link = std::make_shared<MockLink>(config);
        break;
#endif
    case LinkConfiguration::TypeLast:
    default:
        break;
    }

    if (!link) {
        return false;
    }

    if (!link->_allocateMavlinkChannel(_channels, _vehicleServices.signingKeys())) {
        qCWarning(LinkManagerLog) << "Link failed to setup mavlink channels";
        return false;
    }

    // Set up signal connections before adding to list, so link is fully initialized
    (void) connect(link.get(), &LinkInterface::communicationError, this, &LinkManager::_communicationError);
    (void) connect(link.get(), &LinkInterface::bytesReceived, MAVLinkProtocol::instance(), &MAVLinkProtocol::receiveBytes);
    (void) connect(link.get(), &LinkInterface::bytesSent, MAVLinkProtocol::instance(), &MAVLinkProtocol::logSentBytes);
    (void) connect(link.get(), &LinkInterface::connected, this, &LinkManager::_linkConnected);
    (void) connect(link.get(), &LinkInterface::disconnected, this, &LinkManager::_linkDisconnected);

    MAVLinkProtocol::instance()->resetMetadataForLink(link.get());

    // Try to connect before adding to active links list
    if (!link->_connect()) {
        (void) disconnect(link.get(), &LinkInterface::communicationError, this, &LinkManager::_communicationError);
        (void) disconnect(link.get(), &LinkInterface::bytesReceived, MAVLinkProtocol::instance(), &MAVLinkProtocol::receiveBytes);
        (void) disconnect(link.get(), &LinkInterface::bytesSent, MAVLinkProtocol::instance(), &MAVLinkProtocol::logSentBytes);
        (void) disconnect(link.get(), &LinkInterface::disconnected, this, &LinkManager::_linkDisconnected);
        link->_freeMavlinkChannel(_channels);
        config->setLink(nullptr);
        return false;
    }

    {
        QGCMutexLocker locker(_linksMutex);
        _rgLinks.append(link);
    }
    config->setLink(link);

    return true;
}

void LinkManager::_linkConnected()
{
    const LinkInterface* const link = qobject_cast<LinkInterface*>(sender());
    const SharedLinkConfigurationPtr config = link ? link->linkConfiguration() : nullptr;
    if (config) {
        config->noteConnected();
#ifndef QGC_NO_SERIAL_LINK
        // The port is open, so on Android the user has let QGC open its device by now, if only after the link
        // was saved.
        if (_usePersistentPortName(config.get())) {
            saveLinkConfigurationList();
        }
#endif
    }
}

void LinkManager::_communicationError(const QString& title, const QString& error)
{
    const LinkInterface* const link = qobject_cast<LinkInterface*>(sender());
    _reportCommunicationError(link ? link->linkConfiguration().get() : nullptr, title, error);
}

void LinkManager::_reportCommunicationError(const LinkConfiguration* config, const QString& title, const QString& error)
{
    // Auto-connect links retry on a timer; a popup per failed attempt is just noise. Log only.
    if (config && config->isAutoConnect() && !config->suppressAutoReconnect()) {
        qCDebug(LinkManagerLog) << "Auto-connect link error (will retry):" << title << error;
        return;
    }

    // Dynamic links recreated on a timer: only the first attempt of a failure streak pops up
    if (config && (config->reconnectAttempts() > 1)) {
        qCDebug(LinkManagerLog) << "Link error on retry:" << title << error;
        return;
    }

    QGC::showAppMessage(error, title);
}

SharedLinkInterfacePtr LinkManager::mavlinkForwardingLink()
{
    QGCMutexLocker locker(_linksMutex);

    for (const SharedLinkInterfacePtr& link : _rgLinks) {
        const SharedLinkConfigurationPtr linkConfig = link->linkConfiguration();
        if (linkConfig && (linkConfig->type() == LinkConfiguration::TypeUdp) && (linkConfig->name() == _mavlinkForwardingLinkName)) {
            return link;
        }
    }

    return nullptr;
}

SharedLinkInterfacePtr LinkManager::mavlinkForwardingSupportLink()
{
    QGCMutexLocker locker(_linksMutex);

    for (const SharedLinkInterfacePtr& link : _rgLinks) {
        const SharedLinkConfigurationPtr linkConfig = link->linkConfiguration();
        if (linkConfig && (linkConfig->type() == LinkConfiguration::TypeUdp) && (linkConfig->name() == _mavlinkForwardingSupportLinkName)) {
            return link;
        }
    }

    return nullptr;
}

void LinkManager::disconnectAll()
{
    QList<SharedLinkInterfacePtr> links;
    {
        QGCMutexLocker locker(_linksMutex);
        links = _rgLinks;
    }

    for (const SharedLinkInterfacePtr& sharedLink : links) {
        sharedLink->disconnect();
    }
}

void LinkManager::_linkDisconnected()
{
    LinkInterface* const link = qobject_cast<LinkInterface*>(sender());

    if (!link) {
        return;
    }

    SharedLinkInterfacePtr linkToCleanup;
    SharedLinkConfigurationPtr config;
    {
        QGCMutexLocker locker(_linksMutex);

        for (auto it = _rgLinks.begin(); it != _rgLinks.end(); ++it) {
            if (it->get() == link) {
                config = it->get()->linkConfiguration();
                const QString linkName = config ? config->name() : QStringLiteral("<null config>");
                qCDebug(LinkManagerLog) << linkName << "use_count:" << it->use_count();
                linkToCleanup = *it;
                (void) _rgLinks.erase(it);
                break;
            }
        }
    }

    if (!linkToCleanup) {
        qCDebug(LinkManagerLog) << "link already removed";
        return;
    }

    if (config) {
        config->noteDisconnected();
        config->setLink(nullptr);

        if (config->isDynamic() && (config->name() == _mavlinkForwardingSupportLinkName) && _mavlinkSupportForwardingEnabled) {
            _mavlinkSupportForwardingEnabled = false;
            emit mavlinkSupportForwardingEnabledChanged();
        }
    }

    (void) disconnect(link, &LinkInterface::communicationError, this, &LinkManager::_communicationError);
    (void) disconnect(link, &LinkInterface::bytesReceived, MAVLinkProtocol::instance(), &MAVLinkProtocol::receiveBytes);
    (void) disconnect(link, &LinkInterface::bytesSent, MAVLinkProtocol::instance(), &MAVLinkProtocol::logSentBytes);
    (void) disconnect(link, &LinkInterface::connected, this, &LinkManager::_linkConnected);
    (void) disconnect(link, &LinkInterface::disconnected, this, &LinkManager::_linkDisconnected);

    link->_freeMavlinkChannel(_channels);
}

SharedLinkInterfacePtr LinkManager::sharedLinkInterfacePointerForLink(const LinkInterface* link)
{
    QGCMutexLocker locker(_linksMutex);

    for (const SharedLinkInterfacePtr& sharedLink : _rgLinks) {
        if (sharedLink.get() == link) {
            return sharedLink;
        }
    }

    // Link not found - this is normal during disconnect when queued signals are still processing.
    // Callers should check for nullptr return value.
    qCDebug(LinkManagerLog) << "link not in list (likely disconnected)";
    return SharedLinkInterfacePtr(nullptr);
}

bool LinkManager::_connectionsSuspendedMsg() const
{
    if (_connectionsSuspended) {
        QGC::showAppMessage(tr("Connect not allowed: %1").arg(_connectionsSuspendedReason));
        return true;
    }

    return false;
}

void LinkManager::saveLinkConfigurationList()
{
    QSettings settings;
    settings.remove(LinkConfiguration::settingsRoot());

    const QMetaEnum linkTypes = QMetaEnum::fromType<LinkConfiguration::LinkType>();
    int trueCount = 0;
    for (int i = 0; i < _rgLinkConfigs.count(); i++) {
        SharedLinkConfigurationPtr linkConfig = _rgLinkConfigs[i];
        if (!linkConfig) {
            qCWarning(LinkManagerLog) << "Internal error for link configuration in LinkManager";
            continue;
        }

        if (linkConfig->isDynamic()) {
            continue;
        }

        const QString root = LinkConfiguration::settingsRoot() + QStringLiteral("/Link%1").arg(trueCount++);
        settings.setValue(root + "/name", linkConfig->name());
        // Only older versions need the numeric index, which depends on the enabled transports.
        settings.setValue(root + "/type", linkConfig->type());
        settings.setValue(root + "/typeName", QString::fromLatin1(linkTypes.valueToKey(linkConfig->type())));
        settings.setValue(root + "/auto", linkConfig->isAutoConnect());
        settings.setValue(root + "/high_latency", linkConfig->isHighLatency());
        linkConfig->saveSettings(settings, root);
    }

    for (const auto& entry : std::as_const(_unavailableLinkSettings)) {
        settings.beginGroup(LinkConfiguration::settingsRoot() + QStringLiteral("/Link%1").arg(trueCount++));
        for (const auto& [key, value] : entry.asKeyValueRange()) {
            settings.setValue(key, value);
        }
        settings.endGroup();
    }
    settings.setValue(LinkConfiguration::settingsRoot() + "/count", trueCount);
}

void LinkManager::loadLinkConfigurationList()
{
    QSettings settings;
    const QMetaEnum linkTypes = QMetaEnum::fromType<LinkConfiguration::LinkType>();
    _unavailableLinkSettings.clear();
    // Is the group even there?
    if (settings.contains(LinkConfiguration::settingsRoot() + "/count")) {
        // Find out how many configurations we have
        const int count = settings.value(LinkConfiguration::settingsRoot() + "/count").toInt();
        for (int i = 0; i < count; i++) {
            const QString root = LinkConfiguration::settingsRoot() + QStringLiteral("/Link%1").arg(i);
            QByteArray typeName = settings.value(root + "/typeName").toByteArray();
            if (typeName.isEmpty()) {
                // Legacy Mock and Log Replay IDs overlap. Both wrote a distinguishing key.
                if (settings.contains(root + "/logFilename")) {
                    typeName = "TypeLogReplay";
                } else if (settings.contains(root + "/FirmwareType")) {
                    typeName = "TypeMock";
                }
            }
            const int type = typeName.isEmpty() ? settings.value(root + "/type", -1).toInt() : linkTypes.keyToValue(typeName.constData());
            if (!typeName.isEmpty() && (type < 0)) {
                // Editing another link must not erase a transport omitted from this build.
                settings.beginGroup(root);
                QVariantMap entry;
                for (const QString& key : settings.allKeys()) {
                    entry.insert(key, settings.value(key));
                }
                settings.endGroup();
                entry.insert(QStringLiteral("typeName"), QString::fromLatin1(typeName));
                _unavailableLinkSettings.append(std::move(entry));
                continue;
            }
            if ((type < 0) || (type >= LinkConfiguration::TypeLast)) {
                qCWarning(LinkManagerLog) << "Link Configuration" << root << "an invalid type:" << type;
                continue;
            }

            if (!settings.contains(root + "/name")) {
                qCWarning(LinkManagerLog) << "Link Configuration" << root << "has no name.";
                continue;
            }

            const QString name = settings.value(root + "/name").toString();
            if (name.isEmpty()) {
                qCWarning(LinkManagerLog) << "Link Configuration" << root << "has an empty name.";
                continue;
            }

            if (LinkConfiguration* const link = LinkConfiguration::createSettings(type, name)) {
                const bool autoConnect = settings.value(root + "/auto").toBool();
                link->setAutoConnect(autoConnect);
                const bool highLatency = settings.value(root + "/high_latency").toBool();
                link->setHighLatency(highLatency);
                if (auto* const udp = qobject_cast<UDPConfiguration*>(link)) {
                    udp->setLocalPort(SettingsManager::instance()->autoConnectSettings()->udpListenPort()->rawValue().toUInt());
                }
                link->loadSettings(settings, root);
                addConfiguration(link);
            }
        }
    }

    // Enable automatic Serial PX4/3DR Radio hunting
    _configurationsLoaded = true;
}

void LinkManager::_addUDPAutoConnectLink()
{
    if (!_autoConnectSettings->autoConnectUDP()->rawValue().toBool()) {
        return;
    }

    _retryDynamicUdpLink(_defaultUDPLinkName, [this](UDPConfiguration& udpConfig) {
        udpConfig.setAutoConnect(true);
        // Listening is this link's main job; an unresolvable target must not stop it
        udpConfig.setRequireResolvedHosts(false);
        udpConfig.setLocalPort(_autoConnectSettings->udpListenPort()->rawValue().toUInt());
        const QString targetHostIP = _autoConnectSettings->udpTargetHostIP()->rawValue().toString();
        if (!targetHostIP.isEmpty()) {
            udpConfig.addHost(targetHostIP, _autoConnectSettings->udpTargetHostPort()->rawValue().toUInt());
        }
    });
}

void LinkManager::_addMAVLinkForwardingLink()
{
    if (!SettingsManager::instance()->mavlinkSettings()->forwardMavlink()->rawValue().toBool()) {
        return;
    }

    _retryDynamicUdpLink(_mavlinkForwardingLinkName, [](UDPConfiguration& udpConfig) {
        udpConfig.setForwarding(true);
        udpConfig.addHost(SettingsManager::instance()->mavlinkSettings()->forwardMavlinkHostName()->rawValue().toString());
    });
}

void LinkManager::_retryDynamicUdpLink(const QString& name, const std::function<void(UDPConfiguration&)>& configure)
{
    SharedLinkConfigurationPtr config = _findDynamicUdpConfiguration(name);
    if (config && (config->link() || !config->reconnectReady())) {
        return;
    }

    UDPConfiguration udpConfig(name);
    udpConfig.setDynamic(true);
    configure(udpConfig);

    // Reuse the config on retry so its backoff applies and configs don't pile up
    if (config) {
        config->copyFrom(&udpConfig);
        qCDebug(LinkManagerLog) << "Retrying dynamic UDP link:" << name;
    } else {
        config = addConfiguration(new UDPConfiguration(&udpConfig));
        qCDebug(LinkManagerLog) << "New dynamic UDP link added:" << name << udpConfig.hostList();
    }

    config->noteReconnectAttempt();
    createConnectedLink(config);
}

SharedLinkConfigurationPtr LinkManager::_findDynamicUdpConfiguration(const QString& name) const
{
    // User-created links may use the same name; those must never be reused
    for (const SharedLinkConfigurationPtr& config : _rgLinkConfigs) {
        if (config && config->isDynamic() && (config->type() == LinkConfiguration::TypeUdp) && (config->name() == name)) {
            return config;
        }
    }

    return nullptr;
}

void LinkManager::_reconnectAutoConnectLinks()
{
    for (SharedLinkConfigurationPtr& config : _rgLinkConfigs) {
        if (!config || config->isDynamic() || !config->isAutoConnect()) {
            continue;
        }

        // Only re-establish links started this session (boot or manual connect); a freshly
        // added auto-connect config waits for next app start rather than connecting now.
        if (config->link() || config->suppressAutoReconnect() || !config->autoConnectStarted()) {
            continue;
        }

        // Exponential backoff between attempts so a dead host isn't hammered every tick.
        if (!config->reconnectReady()) {
            continue;
        }

        qCDebug(LinkManagerLog) << "Reconnecting auto-connect link" << config->name();
        config->noteReconnectAttempt();
        createConnectedLink(config);
    }
}

void LinkManager::_updateAutoConnectLinks()
{
#ifndef QGC_NO_SERIAL_LINK
    // Existing links still need fresh unplug checks while new connections are suspended.
    const auto ports = SerialPortManager::instance()->availablePorts();
#endif
    if (_connectionsSuspended) {
        return;
    }

    _addUDPAutoConnectLink();
    _addMAVLinkForwardingLink();
    _reconnectAutoConnectLinks();

#ifndef QGC_NO_SERIAL_LINK
    if (_serialAutoConnect) {
        _serialAutoConnect->update(ports,
                                   {_autoConnectSettings->autoConnectPixhawk()->rawValue().toBool(), _autoConnectSettings->autoConnectSiKRadio()->rawValue().toBool(),
                                    _autoConnectSettings->autoConnectLibrePilot()->rawValue().toBool()});
    }
#endif
}

void LinkManager::shutdown()
{
    setConnectionsSuspended(tr("Shutdown"));
    disconnectAll();

    // Wait for all the vehicles to go away to ensure an orderly shutdown and deletion of all objects
    while (_vehicleServices.hasVehicles && _vehicleServices.hasVehicles()) {
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
    }
}

QStringList LinkManager::linkTypeStrings() const
{
    //-- Must follow same order as enum LinkType in LinkConfiguration.h
    static QStringList list;
    if (!list.isEmpty()) {
        return list;
    }

#ifndef QGC_NO_SERIAL_LINK
    list += tr("Serial");
#endif
    list += tr("UDP");
    list += tr("TCP");
    list += tr("Bluetooth");
    list += tr("Log Replay");
#ifdef QGC_ENABLE_MOCKLINK
    list += tr("Mock Link");
#endif

    if (list.size() != static_cast<int>(LinkConfiguration::TypeLast)) {
        qCWarning(LinkManagerLog) << "Internal error";
    }

    return list;
}

void LinkManager::endConfigurationEditing(LinkConfiguration* config, LinkConfiguration* editedConfig)
{
    if (!config || !editedConfig) {
        qCWarning(LinkManagerLog) << "Internal error";
        return;
    }

    config->copyFrom(editedConfig);
#ifndef QGC_NO_SERIAL_LINK
    // The persistent name of the port may have changed while the editor was open.
    (void) _usePersistentPortName(config);
#endif
    saveLinkConfigurationList();
    emit config->nameChanged(config->name());
    // Discard temporary duplicate
    delete editedConfig;
}

void LinkManager::endCreateConfiguration(LinkConfiguration* config)
{
    if (!config) {
        qCWarning(LinkManagerLog) << "Internal error";
        return;
    }

    addConfiguration(config);
#ifndef QGC_NO_SERIAL_LINK
    // The persistent name of the port may have changed since the port was chosen in the editor.
    (void) _usePersistentPortName(config);
#endif
    saveLinkConfigurationList();
}

LinkConfiguration* LinkManager::createConfiguration(int type, const QString& name)
{
#ifndef QGC_NO_SERIAL_LINK
    if (static_cast<LinkConfiguration::LinkType>(type) == LinkConfiguration::TypeSerial) {
        _updateSerialPorts();
    }
#endif

    return LinkConfiguration::createSettings(type, name);
}

LinkConfiguration* LinkManager::startConfigurationEditing(LinkConfiguration* config)
{
    if (!config) {
        qCWarning(LinkManagerLog) << "Internal error";
        return nullptr;
    }

    LinkConfiguration* const editedConfig = LinkConfiguration::duplicateSettings(config);
#ifndef QGC_NO_SERIAL_LINK
    if (auto* const serialConfig = qobject_cast<SerialConfiguration*>(editedConfig)) {
        _updateSerialPorts();
        // The editor lists ports by their persistent names, so a link saved by the system location of its port
        // takes that name here.
        serialConfig->setPortName(SerialPortManager::instance()->persistentName(serialConfig->portName()));
    }
#endif

    return editedConfig;
}

void LinkManager::removeConfiguration(LinkConfiguration* config)
{
    if (!config) {
        qCWarning(LinkManagerLog) << "Internal error";
        return;
    }

    LinkInterface* const link = config->link();
    if (link) {
        link->disconnect();
    }

    _removeConfiguration(config);
    saveLinkConfigurationList();
}

void LinkManager::createMavlinkForwardingSupportLink()
{
    SharedLinkConfigurationPtr config = _findDynamicUdpConfiguration(_mavlinkForwardingSupportLinkName);
    if (config && config->link()) {
        return;
    }

    UDPConfiguration udpConfig(_mavlinkForwardingSupportLinkName);
    udpConfig.setDynamic(true);
    udpConfig.setForwarding(true);
    udpConfig.addHost(SettingsManager::instance()->mavlinkSettings()->forwardMavlinkAPMSupportHostName()->rawValue().toString());

    if (config) {
        config->copyFrom(&udpConfig);
    } else {
        config = addConfiguration(new UDPConfiguration(&udpConfig));
    }

    if (!createConnectedLink(config)) {
        return;
    }

    // Cleared again in _linkDisconnected if the connect fails
    _mavlinkSupportForwardingEnabled = true;
    emit mavlinkSupportForwardingEnabledChanged();
}

void LinkManager::_removeConfiguration(const LinkConfiguration* config)
{
    (void) _qmlConfigurations->removeOne(config);

    for (auto it = _rgLinkConfigs.begin(); it != _rgLinkConfigs.end(); ++it) {
        if (it->get() == config) {
            (void) _rgLinkConfigs.erase(it);
            return;
        }
    }

    qCWarning(LinkManagerLog) << "called with unknown config";
}

bool LinkManager::isBluetoothAvailable()
{
    return BluetoothConfiguration::isBluetoothAvailable();
}

bool LinkManager::containsLink(const LinkInterface* link)
{
    QGCMutexLocker locker(_linksMutex);

    for (const SharedLinkInterfacePtr& sharedLink : _rgLinks) {
        if (sharedLink.get() == link) {
            return true;
        }
    }

    return false;
}

SharedLinkConfigurationPtr LinkManager::addConfiguration(LinkConfiguration* config)
{
    (void) _qmlConfigurations->append(config);
    (void) _rgLinkConfigs.append(SharedLinkConfigurationPtr(config));

    return _rgLinkConfigs.last();
}

bool LinkManager::containsConfiguration(const QString& name) const
{
    return std::ranges::any_of(_rgLinkConfigs, [&name](const SharedLinkConfigurationPtr& config) { return config && (config->name() == name); });
}

void LinkManager::startAutoConnectedLinks()
{
    for (SharedLinkConfigurationPtr& sharedConfig : _rgLinkConfigs) {
        if (sharedConfig->isAutoConnect()) {
            sharedConfig->setAutoConnectStarted(true);
            createConnectedLink(sharedConfig);
        }
    }
}

LogReplayLink* LinkManager::startLogReplay(const QString& logFile)
{
    LogReplayConfiguration* const linkConfig = new LogReplayConfiguration(tr("Log Replay"));
    linkConfig->setLogFilename(logFile);
    linkConfig->setName(linkConfig->logFilenameShort());

    SharedLinkConfigurationPtr sharedConfig = addConfiguration(linkConfig);
    if (createConnectedLink(sharedConfig)) {
        return qobject_cast<LogReplayLink*>(sharedConfig->link());
    }

    _removeConfiguration(linkConfig);
    return nullptr;
}

bool LinkManager::isLinkUSBDirect([[maybe_unused]] const LinkInterface* link)
{
#ifndef QGC_NO_SERIAL_LINK
    const SerialLink* const serialLink = qobject_cast<const SerialLink*>(link);
    if (!serialLink) {
        return false;
    }

    const SharedLinkConfigurationPtr config = serialLink->linkConfiguration();
    if (!config) {
        return false;
    }

    const SerialConfiguration* const serialConfig = qobject_cast<const SerialConfiguration*>(config.get());
    if (serialConfig && serialConfig->usbDirect()) {
        return link;
    }
#endif

    return false;
}

#ifndef QGC_NO_SERIAL_LINK  // Serial Only Functions

void LinkManager::_updateSerialPorts()
{
    QStringList portList;
    QStringList displayList;
    const auto inventory = SerialPortManager::instance()->availablePorts();
    for (const SerialPortManager::Port& info : inventory) {
        portList += SerialPortManager::instance()->persistentName(info.systemLocation);
        displayList += info.displayName.isEmpty() ? info.portName : info.displayName;
    }
    // Listed at each scan: udev makes a port's links just after the port appears
    QStringList linkList = SerialPortManager::instance()->portLinks();
    const bool portsChanged = (_commPortList != portList) || (_commPortLinkList != linkList);
    const bool displayChanged = _commPortDisplayList != displayList;
    _commPortList = std::move(portList);
    _commPortDisplayList = std::move(displayList);
    _commPortLinkList = std::move(linkList);
    if (portsChanged) {
        emit commPortsChanged();
    }
    if (displayChanged) {
        emit commPortStringsChanged();
    }
}

bool LinkManager::_usePersistentPortName(LinkConfiguration* config)
{
    auto* const serialConfig = qobject_cast<SerialConfiguration*>(config);
    // A dynamic configuration is not saved: automatic connection makes one for a port each time it finds it.
    if (!serialConfig || serialConfig->isDynamic()) {
        return false;
    }

    // Asked of the last scan, which is recent: the inventory is scanned every second, and on Android also when
    // the user lets QGC open a device.
    const QString persistentName = SerialPortManager::instance()->persistentName(serialConfig->portName());
    if (persistentName == serialConfig->portName()) {
        return false;
    }
    serialConfig->setPortName(persistentName);
    return true;
}

QStringList LinkManager::serialPortStrings()
{
    if (_commPortDisplayList.isEmpty()) {
        _updateSerialPorts();
    }

    return _commPortDisplayList;
}

QStringList LinkManager::serialPorts()
{
    if (_commPortList.isEmpty()) {
        _updateSerialPorts();
    }

    return _commPortList;
}

QStringList LinkManager::serialBaudRates()
{
    return SerialConfiguration::supportedBaudRates();
}

QString LinkManager::serialPortLinkTo(const QString& portName) const
{
    for (const QString& link : _commPortLinkList) {
        if (SerialPortManager::instance()->isSamePort(link, portName)) {
            return link;
        }
    }
    return {};
}

bool LinkManager::serialPortHasFlowControl(const QString& portName) const
{
    const std::optional<SerialPortManager::Port> port = SerialPortManager::instance()->port(portName);
    return !port || port->hardwareFlowControl;
}

#endif  // QGC_NO_SERIAL_LINK
