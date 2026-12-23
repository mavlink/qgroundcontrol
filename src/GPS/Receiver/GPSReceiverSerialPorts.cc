#include "GPSReceiverSerialPorts.h"

#include <optional>
#include <utility>

#include <QtCore/QRegularExpression>
#include <QtCore/QSet>
#include <QtCore/QSettings>

#include "GPSReceiverConfig.h"
#include "GPSReceiverMemory.h"
#include "GPSTransport.h"
#include "QGCFileHelper.h"
#ifndef QGC_NO_SERIAL_LINK
#include "SerialGPSTransport.h"
#include "SerialPortManager.h"
#endif

#ifndef QGC_NO_SERIAL_LINK

GPSReceiverSerialPorts::GPSReceiverSerialPorts(SerialPortManager* manager, QObject* parent)
    : QObject(parent)
    , _ports(manager)
    , _transportFactory([](const QString& location, GPSCancelToken cancelToken) { return std::make_unique<SerialGPSTransport>(location, std::move(cancelToken)); })
{
    if (manager) {
        connect(manager, &SerialPortManager::portsEnumerated, this, &GPSReceiverSerialPorts::enumerated);
    }
}

bool GPSReceiverSerialPorts::supported()
{
    return true;
}

QList<int> GPSReceiverSerialPorts::baudRates()
{
    QList<int> rates;
    const QStringList supported = SerialPortManager::supportedBaudRates();
    for (const QString& text : supported) {
        const uint32_t rate = text.toUInt();
        if (gpsValidExplicitBaudRate(rate) && !rates.contains(static_cast<int>(rate))) {
            rates.append(static_cast<int>(rate));
        }
    }
    return rates;
}

void GPSReceiverSerialPorts::scan()
{
    if (_ports) {
        (void) _ports->availablePorts();
    }
}

void GPSReceiverSerialPorts::rescan()
{
    if (_ports) {
        _ports->rescan();
    }
}

bool GPSReceiverSerialPorts::available(const QString& device) const
{
    if (device.isEmpty() || !_ports) {
        return false;
    }
    (void) _ports->availablePorts();
    const std::optional<SerialPortManager::Port> port = _ports->port(device);
    return port && !port->bootloader;
}

QString GPSReceiverSerialPorts::label(const QString& device) const
{
    // Only a USB port on Android is without access while it is not listed: its device is detached, or QGC may not
    // open it. Its address is another one each time the device is attached and its stable name is made of IDs, so
    // neither tells the user which device is meant.
    const bool named = !_ports || _ports->port(device) || _ports->hasAccess(device);
    if (!named) {
        return {};
    }
    const QString name = location(device);
    // Linux links a USB port without a serial number by its place, such as pci-0000:80:14.0-usb-0:9.3:1.0.
    static const QRegularExpression usbPath(QStringLiteral("/by-path/.*-usb(?:v\\d)?-\\d+:([\\d.]+):"));
    const auto socket = usbPath.match(name);
    //: %1 is the position of a USB port, such as 9.3 for the third port of a hub in port 9
    return socket.hasMatch() ? tr("USB port %1").arg(socket.captured(1)) : name;
}

bool GPSReceiverSerialPorts::allowed(const QString& device) const
{
    return !_ports || _ports->hasAccess(device);
}

GPSSerialClaim GPSReceiverSerialPorts::claim(const QString& device)
{
    if (!_ports) {
        return nullptr;
    }
    //: Ends the sentence "Cannot connect the link: the serial port is in use by ..."
    const QString owner = tr("the GPS receiver");
    // By the system location, which the session opens. A claim by a name that survives replugging would be on the
    // port that the device comes back as, while the worker of the session that lost it may still hold the claim.
    const QString port = location(device);
    GPSSerialClaim claimed = _ports->reservePort(port, owner);
    if (claimed) {
        _claims.insert(port, claimed);
    }
    return claimed;
}

bool GPSReceiverSerialPorts::requestAccess(const QString& device)
{
    return _ports && _ports->requestAccess(device);
}

QString GPSReceiverSerialPorts::location(const QString& device) const
{
    const std::optional<SerialPortManager::Port> port = _ports ? _ports->port(device) : std::nullopt;
    return port ? port->systemLocation : device.trimmed();
}

QString GPSReceiverSerialPorts::identity(const QString& location) const
{
    const auto port = _ports ? _ports->port(location) : std::nullopt;
    if (!port || port->bootloader) {
        return {};
    }
    return port->physicalDeviceId.isEmpty() ? port->stableName : port->physicalDeviceId;
}

QString GPSReceiverSerialPorts::persistentName(const QString& device) const
{
    if (!_ports) {
        return device;
    }
    QString persistent = _ports->persistentName(device);
    if (persistent != location(device)) {
        return persistent;
    }
    // Prefer an unambiguous serial number. Otherwise keep the receiver and its detection history on the socket.
    for (const auto& directory : {QStringLiteral("/by-id"), QStringLiteral("/by-path")}) {
        const auto links = _ports->portLinks(_usbLinkDirectory + directory);
        for (const auto& link : links) {
            if (_ports->isSamePort(link, persistent) && !sharedUsbLink(link)) {
                return link;
            }
        }
    }
    return persistent;
}

QString GPSReceiverSerialPorts::detectionSource(const QString& device) const
{
    if (!_ports) {
        return {};
    }
    const QString deviceId = identity(device);
    const QString persistent = persistentName(device);
    if (deviceId.startsWith(u'/') || (_ports->hasUniqueSerialNumber(device) && !persistent.contains(QStringLiteral("/by-path/")))) {
        return QStringLiteral("usb:") + deviceId;
    }
    return QStringLiteral("serial:") + persistent;
}

bool GPSReceiverSerialPorts::samePort(const QString& first, const QString& second) const
{
    return _ports && _ports->isSamePort(first, second);
}

bool GPSReceiverSerialPorts::sameDevice(const QString& device, const QString& location) const
{
    if (device.isEmpty() || !_ports) {
        return false;
    }
    if (_ports->isSamePort(device, location)) {
        return true;
    }
    const auto candidate = _ports->port(location);
    if (!candidate) {
        return false;
    }
    // A shared stable name resolves to neither port. Discovery must skip both.
    if (candidate->stableName == device) {
        return true;
    }
    const auto named = _ports->port(device);
    return named && !named->physicalDeviceId.isEmpty() && named->physicalDeviceId == candidate->physicalDeviceId;
}

bool GPSReceiverSerialPorts::hasUniqueSerialNumber(const QString& device) const
{
    return _ports && _ports->hasUniqueSerialNumber(device);
}

bool GPSReceiverSerialPorts::sharedUsbLink(const QString& device) const
{
    if (!_ports || !device.contains(QStringLiteral("/by-id/"))) {
        return false;
    }
    // A by-id link that once named two receivers can resolve to either one after a restart.
    const QString key = QStringLiteral("GPS/SharedUsb/") + QGCFileHelper::computeHash(device.toUtf8());
    QSettings settings;
    if (settings.contains(key)) {
        return true;
    }
    const auto port = _ports->port(device);
    if (!port || _ports->hasUniqueSerialNumber(device)) {
        return false;
    }
    // Missing serial information can be temporary. Only remember a positively shared identifier.
    if (!port->physicalDeviceId.isEmpty() && !port->physicalDeviceId.startsWith(u'/')) {
        settings.setValue(key, true);
    }
    return true;
}

bool GPSReceiverSerialPorts::otherBoard(const QString& device) const
{
    const auto port = _ports ? _ports->port(device) : std::nullopt;
    return port && port->boardType != QGCSerialPortInfo::BoardTypeUnknown && port->boardType != QGCSerialPortInfo::BoardTypeRTKGPS;
}

QStringList GPSReceiverSerialPorts::rtkReceiverPorts(const QString& pending, const std::function<bool(const QString& location)>& excluded) const
{
    QStringList receivers;
    if (!_ports) {
        return receivers;
    }
    QSet<QString> seenDevices;
    const auto ports = _ports->availablePorts();
    for (const auto& port : ports) {
        if (port.boardType != QGCSerialPortInfo::BoardTypeRTKGPS || port.bootloader || excluded(port.systemLocation)) {
            continue;
        }
        // A labelled NMEA interface remains a receiver candidate on composite GPS devices.
        const bool primary = SerialPortManager::isPrimaryInterface(port, seenDevices);
        if ((primary || port.description.contains(QStringLiteral("NMEA"))) && (port.systemLocation == pending || _ports->canReservePort(port.systemLocation))) {
            receivers.append(port.systemLocation);
        }
    }
    return receivers;
}

GPSReceiverWorker::TransportFactory GPSReceiverSerialPorts::transportFactory(const QString& location, GPSSerialClaim claim) const
{
    return [location, claim = std::move(claim), factory = _transportFactory](GPSCancelToken cancelToken) { return factory(location, std::move(cancelToken)); };
}

bool GPSReceiverSerialPorts::updateEntries(const QString& savedDevice)
{
    if (!_ports) {
        return false;
    }
    // Just after a scan the manager returns that inventory without scanning again.
    const QList<SerialPortManager::Port> available = _ports->availablePorts();
    const bool ambiguous = sharedUsbLink(savedDevice);
    QList<GPSSerialPortEntry> entries;
    entries.reserve(available.size());
    for (const auto& port : available) {
        // The USB product string, else the name of a known board.
        QString name = port.description.trimmed().isEmpty() ? port.boardName : port.description.trimmed();
        // Receivers of one make share a USB name. Another one may be plugged into the same socket by now.
        const QString lastBase = otherBoard(port.systemLocation) ? QString() : GPSReceiverMemory(detectionSource(port.systemLocation), false).base(GPSType::automatic).identity;
        if (!lastBase.isEmpty()) {
            //: %1 is a GNSS receiver's model and firmware, such as ZED-F9P HPG 1.51
            name = tr("%1 (last used here)").arg(lastBase);
        }
        //: %1 is a serial device's name, such as u-blox GNSS receiver; %2 its path, such as /dev/ttyACM0 or COM3
        QString label = name.isEmpty() ? port.systemLocation : tr("%1 – %2").arg(name, port.systemLocation);
        if (port.physicalDeviceId.startsWith(QStringLiteral("/sys/"))) {
            label = tr("%1 (USB %2)").arg(label, port.physicalDeviceId.section(u'/', -1));
        }
        if (_ports->isPortReserved(port.systemLocation) && _claims.value(port.systemLocation).expired()) {
            //: %1 is a serial device that another QGroundControl connection, such as a vehicle link, uses
            label = tr("%1 (in use)").arg(label);
        }
        // The port that the saved device names by another name than the one to save it by takes the latter only
        // once the receiver has connected on it. Until then the picker finds its selection by the saved name.
        const bool savedPort = !ambiguous && _ports->isSamePort(savedDevice, port.systemLocation);
        entries.append({.value = savedPort ? savedDevice : _ports->persistentName(port.systemLocation), .label = label});
    }
    return std::exchange(_entries, entries) != entries;
}

#else

GPSReceiverSerialPorts::GPSReceiverSerialPorts(SerialPortManager*, QObject* parent)
    : QObject(parent)
{}

bool GPSReceiverSerialPorts::supported()
{
    return false;
}

QList<int> GPSReceiverSerialPorts::baudRates()
{
    return {};
}

void GPSReceiverSerialPorts::scan() {}

void GPSReceiverSerialPorts::rescan() {}

bool GPSReceiverSerialPorts::available(const QString&) const
{
    return false;
}

QString GPSReceiverSerialPorts::label(const QString& device) const
{
    return location(device);
}

bool GPSReceiverSerialPorts::allowed(const QString&) const
{
    return true;
}

GPSSerialClaim GPSReceiverSerialPorts::claim(const QString&)
{
    return nullptr;
}

bool GPSReceiverSerialPorts::requestAccess(const QString&)
{
    return false;
}

QString GPSReceiverSerialPorts::location(const QString& device) const
{
    return device.trimmed();
}

QString GPSReceiverSerialPorts::identity(const QString&) const
{
    return {};
}

QString GPSReceiverSerialPorts::persistentName(const QString& device) const
{
    return device;
}

QString GPSReceiverSerialPorts::detectionSource(const QString&) const
{
    return {};
}

bool GPSReceiverSerialPorts::samePort(const QString&, const QString&) const
{
    return false;
}

bool GPSReceiverSerialPorts::sameDevice(const QString&, const QString&) const
{
    return false;
}

bool GPSReceiverSerialPorts::hasUniqueSerialNumber(const QString&) const
{
    return false;
}

bool GPSReceiverSerialPorts::sharedUsbLink(const QString&) const
{
    return false;
}

bool GPSReceiverSerialPorts::otherBoard(const QString&) const
{
    return false;
}

QStringList GPSReceiverSerialPorts::rtkReceiverPorts(const QString&, const std::function<bool(const QString& location)>&) const
{
    return {};
}

GPSReceiverWorker::TransportFactory GPSReceiverSerialPorts::transportFactory(const QString&, GPSSerialClaim) const
{
    return {};
}

bool GPSReceiverSerialPorts::updateEntries(const QString&)
{
    return false;
}

#endif
