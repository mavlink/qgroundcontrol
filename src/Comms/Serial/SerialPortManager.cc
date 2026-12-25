#include "SerialPortManager.h"

#include <algorithm>
#include <iterator>
#include <utility>

#include <QtCore/QApplicationStatic>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QSet>

#include "QGCLoggingCategory.h"

#ifdef Q_OS_ANDROID
#include "AndroidSerialAccess.h"
#include "AndroidSerialApp.h"
#endif

QGC_LOGGING_CATEGORY(SerialPortManagerLog, "Comms.Serial.SerialPortManager")
Q_APPLICATION_STATIC(SerialPortManager, _serialPortManager)

SerialPortManager::SerialPortManager(QObject* parent, Enumerator enumerator)
    : QObject(parent)
    , _enumerator(enumerator ? std::move(enumerator) : &_enumeratePorts)
{
#ifdef Q_OS_ANDROID
    // Android tells when a USB device is attached, detached or permitted, so the inventory does not wait for the
    // next caller to ask for it.
    (void) connect(AndroidSerial::DeviceWatcher::instance(), &AndroidSerial::DeviceWatcher::devicesChanged, this, &SerialPortManager::rescan);
#endif
}

SerialPortManager* SerialPortManager::instance()
{
    return _serialPortManager();
}

bool SerialPortManager::isPrimaryInterface(const Port& port, QSet<QString>& seenDevices)
{
    if (port.physicalDeviceId.isEmpty()) {
        return true;
    }
    const qsizetype seen = seenDevices.size();
    seenDevices.insert(port.physicalDeviceId);
    return seenDevices.size() != seen;
}

#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
QString SerialPortManager::_usbDevicePath(const QString& sysTtyPath)
{
    const QString path = QFileInfo(sysTtyPath).canonicalFilePath();
    if (path.isEmpty()) {
        return {};
    }

    // Both ACM and USB serial drivers put the tty below the interface, at different depths.
    // Stop at its direct parent so a missing device never groups the ports of an upstream hub.
    QDir dir(path);
    while (!dir.exists(QStringLiteral("bInterfaceNumber"))) {
        if (!dir.cdUp() || dir.isRoot()) {
            return {};
        }
    }
    return dir.cdUp() && dir.exists(QStringLiteral("idVendor")) && dir.exists(QStringLiteral("idProduct")) ? dir.absolutePath() : QString();
}
#endif

QString SerialPortManager::physicalDeviceId(const QSerialPortInfo& info)
{
    if (!info.hasVendorIdentifier() || !info.hasProductIdentifier()) {
        return {};
    }
    if (!info.serialNumber().isEmpty() && info.serialNumber() != QStringLiteral("0")) {
        return QStringLiteral("%1:%2:%3").arg(info.vendorIdentifier()).arg(info.productIdentifier()).arg(info.serialNumber());
    }
#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
    return _usbDevicePath(QStringLiteral("/sys/class/tty/") + info.portName());
#else
    return {};
#endif
}

QList<SerialPortManager::Port> SerialPortManager::_enumeratePorts()
{
    QList<Port> ports;
    for (const QGCSerialPortInfo& info : QGCSerialPortInfo::availablePorts()) {
        Port port;
        port.physicalDeviceId = physicalDeviceId(info);
        port.description = info.description();
        port.systemLocation = info.systemLocation().trimmed();
        port.portName = info.portName().trimmed();
        port.displayName = port.portName;
#ifdef Q_OS_ANDROID
        port.stableName = info.stableName();
        port.hardwareFlowControl = info.hasHardwareFlowControl();
        const QString label = port.description.isEmpty() ? info.manufacturer() : port.description;
        if (!label.isEmpty()) {
            port.displayName = QStringLiteral("%1 (%2)").arg(label, port.portName);
        }
#endif
        (void) info.getBoardInfo(port.boardType, port.boardName);
        port.bootloader = info.isBootloader();
        ports.append(port);
    }
    return ports;
}

QList<SerialPortManager::Port> SerialPortManager::availablePorts()
{
    if (_scanTimer.isValid() && _scanTimer.elapsed() < 1000) {
        return _ports;
    }
    _ports = _enumerator();
    _scanTimer.restart();
    for (auto it = _reservations.begin(); it != _reservations.end(); ++it) {
        if (const Port* const reserved = _portNamed(it.key())) {
            it->listedLocation = reserved->systemLocation;
        }
    }
    QStringList identities;
    QStringList serialPorts;
    serialPorts.reserve(_ports.size());
    for (const Port& port : std::as_const(_ports)) {
        serialPorts.append(port.systemLocation);
        identities.append(port.systemLocation);
        identities.append(port.portName);
        if (!port.stableName.isEmpty()) {
            identities.append(port.stableName);
        }
    }
    if (_serialPorts != serialPorts) {
        _serialPorts = std::move(serialPorts);
        emit serialPortsChanged();
    }
    emit portsEnumerated(identities);
    return _ports;
}

void SerialPortManager::rescan()
{
    _scanTimer.invalidate();
    (void) availablePorts();
}

QString SerialPortManager::displayName(const QString& systemLocation)
{
    (void) availablePorts();
    const Port* const port = _portNamed(systemLocation.trimmed());
    if (!port) {
        return {};
    }
    return port->displayName.isEmpty() ? port->portName : port->displayName;
}

SerialPortManager::ReservationPtr SerialPortManager::reservePort(const QString& systemLocation, const QString& owner)
{
    const QString port = systemLocation.trimmed();
    if (!canReservePort(port)) {
        return {};
    }
    for (auto it = _reservations.begin(); it != _reservations.end();) {
        it = it->reservation.expired() ? _reservations.erase(it) : std::next(it);
    }
    // Held while the device is open, which a link can stop leading to in that time
    const QString location = deviceLocation(port);
    auto reservation = std::make_shared<const Reservation>(Reservation{.systemLocation = location, .owner = owner});
    _reservations.insert(location, {.reservation = reservation, .listedLocation = _systemLocation(location)});
    return reservation;
}

const SerialPortManager::Port* SerialPortManager::_portNamed(const QString& name) const
{
    const Port* found = nullptr;
    for (const Port& port : _ports) {
        if (!port.hasName(name)) {
            continue;
        }
        if (found) {
            return nullptr;
        }
        found = &port;
    }
    if (found) {
        return found;
    }
    const QString target = linkTarget(name);
    if (target.isEmpty()) {
        return nullptr;
    }
    for (const Port& port : _ports) {
        if (port.systemLocation == target) {
            return &port;
        }
    }
    return nullptr;
}

QString SerialPortManager::linkTarget([[maybe_unused]] const QString& name)
{
#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
    QString path = name.trimmed();
    if (path.isEmpty()) {
        return {};
    }
    // As QSerialPortInfoPrivate::portNameToSystemLocation() on Unix
    if (!path.startsWith(QLatin1Char('/')) && !path.startsWith(QLatin1String("./")) && !path.startsWith(QLatin1String("../"))) {
        path.prepend(QLatin1String("/dev/"));
    }
    // Empty when the path, or what it leads to, does not exist
    const QString target = QFileInfo(path).canonicalFilePath();
    return (target == path) ? QString() : target;
#else
    return {};
#endif
}

QString SerialPortManager::deviceLocation(const QString& name)
{
    const QString target = linkTarget(name);
    return target.isEmpty() ? name.trimmed() : target;
}

QStringList SerialPortManager::portLinks([[maybe_unused]] const QString& directory) const
{
    QStringList links;
#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
    const QFileInfoList entries = QDir(directory).entryInfoList(QDir::AllEntries | QDir::System | QDir::NoDotAndDotDot, QDir::Name);
    for (const QFileInfo& entry : entries) {
        const QString link = entry.absoluteFilePath();
        const QString target = linkTarget(link);
        const auto leadsHere = [&target](const Port& port) { return port.systemLocation == target; };
        if (!target.isEmpty() && std::any_of(_ports.cbegin(), _ports.cend(), leadsHere)) {
            links.append(link);
        }
    }
#endif
    return links;
}

QString SerialPortManager::_systemLocation(const QString& name) const
{
    const QString trimmed = name.trimmed();
    const Port* const port = _portNamed(trimmed);
    return port ? port->systemLocation : deviceLocation(trimmed);
}

SerialPortManager::ReservationPtr SerialPortManager::_reservationOf(const QString& name) const
{
    // Compared by what the names stand for now: a stable name stands for another system location once its
    // device has been replugged. A second device of the same stable name leaves it standing for neither, and
    // the reserved port is then the one at the location where the name last found it.
    const QString location = _systemLocation(name);
    for (auto it = _reservations.cbegin(); it != _reservations.cend(); ++it) {
        ReservationPtr reservation = it->reservation.lock();
        if (reservation && (_systemLocation(it.key()) == location || it->listedLocation == location)) {
            return reservation;
        }
    }
    return {};
}

bool SerialPortManager::isPortReserved(const QString& systemLocation) const
{
    return _reservationOf(systemLocation) != nullptr;
}

QString SerialPortManager::reservationOwner(const QString& systemLocation) const
{
    const ReservationPtr reservation = _reservationOf(systemLocation);
    return reservation ? reservation->owner : QString();
}

bool SerialPortManager::isSamePort(const QString& first, const QString& second) const
{
    return _systemLocation(first) == _systemLocation(second);
}

QString SerialPortManager::persistentName(const QString& name) const
{
    QString trimmed = name.trimmed();
    for (const Port& port : _ports) {
        if (port.systemLocation != trimmed && port.portName != trimmed) {
            continue;
        }
        const auto sharesStableName = [&port](const Port& other) { return other.stableName == port.stableName; };
        const bool findsOnlyThisPort = !port.stableName.isEmpty() && std::count_if(_ports.cbegin(), _ports.cend(), sharesStableName) == 1;
        return findsOnlyThisPort ? port.stableName : port.systemLocation;
    }
    return trimmed;
}

std::optional<SerialPortManager::Port> SerialPortManager::port(const QString& name) const
{
    const Port* const port = _portNamed(name.trimmed());
    return port ? std::optional<Port>(*port) : std::nullopt;
}

bool SerialPortManager::hasUniqueSerialNumber(const QString& name) const
{
    const auto* selected = _portNamed(name.trimmed());
    // The Linux USB parent path identifies a socket and can be reused by a different receiver.
    if (!selected || selected->physicalDeviceId.isEmpty() || selected->physicalDeviceId.startsWith(u'/')) {
        return false;
    }
    return std::ranges::count(_ports, selected->physicalDeviceId, &Port::physicalDeviceId) == 1;
}

bool SerialPortManager::_hasPlatformAccess([[maybe_unused]] const QString& name)
{
#ifdef Q_OS_ANDROID
    // Only a USB port takes a permission.
    return !QSerialPortInfo::isUsbLocation(QSerialPortInfo::portNameToSystemLocation(name)) || AndroidSerialAccess::hasUsbPermission(name);
#else
    return true;
#endif
}

bool SerialPortManager::_requestPlatformAccess([[maybe_unused]] const QString& name)
{
#ifdef Q_OS_ANDROID
    return AndroidSerialAccess::requestUsbPermission(name);
#else
    return false;
#endif
}

bool SerialPortManager::_platformAccessDenied([[maybe_unused]] const QString& name)
{
#ifdef Q_OS_ANDROID
    return AndroidSerialAccess::isUsbPermissionDenied(name);
#else
    return false;
#endif
}

bool SerialPortManager::hasAccess(const QString& name) const
{
    return _hasAccess(name);
}

bool SerialPortManager::requestAccess(const QString& name)
{
    return _requestAccess(name);
}

bool SerialPortManager::accessDenied(const QString& name) const
{
    return _accessDenied(name);
}

bool SerialPortManager::canReservePort(const QString& systemLocation) const
{
    return !systemLocation.trimmed().isEmpty() && !isPortReserved(systemLocation);
}

SerialPortManager::ReservationPtr SerialPortManager::excludeFromAutoConnect(const QString& systemLocation)
{
    const QString port = systemLocation.trimmed();
    if (port.isEmpty()) {
        return {};
    }
    for (auto it = _autoConnectExclusions.begin(); it != _autoConnectExclusions.end();) {
        it = it.value().expired() ? _autoConnectExclusions.erase(it) : std::next(it);
    }
    if (auto existing = _autoConnectExclusions.value(port).lock()) {
        return existing;
    }
    auto exclusion = std::make_shared<const Reservation>(Reservation{port});
    _autoConnectExclusions.insert(port, exclusion);
    return exclusion;
}

bool SerialPortManager::canAutoConnectPort(const QString& systemLocation) const
{
    return !isAutoConnectExcluded(systemLocation) && canReservePort(systemLocation);
}

QStringList SerialPortManager::supportedBaudRates()
{
    static const QSet<qint32> kDefaultSupportedBaudRates = {
#ifdef Q_OS_UNIX
        50,     75,
#endif
        110,
#ifdef Q_OS_UNIX
        150,    200,    134,
#endif
        300,    600,    1200,
#ifdef Q_OS_UNIX
        1800,
#endif
        2400,   4800,   9600,
#ifdef Q_OS_WIN
        14400,
#endif
        19200,  38400,
#ifdef Q_OS_WIN
        56000,
#endif
        57600,  115200,
#ifdef Q_OS_WIN
        128000,
#endif
        230400,
#ifdef Q_OS_WIN
        256000,
#endif
        460800, 500000,
#ifdef Q_OS_LINUX
        576000,
#endif
        921600,
    };

    const QList<qint32> activeSupportedBaudRates = QSerialPortInfo::standardBaudRates();

    QSet<qint32> mergedBaudRateSet(kDefaultSupportedBaudRates.constBegin(), kDefaultSupportedBaudRates.constEnd());
    (void) mergedBaudRateSet.unite(QSet<qint32>(activeSupportedBaudRates.constBegin(), activeSupportedBaudRates.constEnd()));

    QList<qint32> mergedBaudRateList = mergedBaudRateSet.values();
    std::sort(mergedBaudRateList.begin(), mergedBaudRateList.end());

    QStringList supportBaudRateStrings{};
    supportBaudRateStrings.reserve(mergedBaudRateList.size());
    for (const qint32 rate : std::as_const(mergedBaudRateList)) {
        supportBaudRateStrings.append(QString::number(rate));
    }

    return supportBaudRateStrings;
}

bool SerialPortManager::isAutoConnectExcluded(const QString& systemLocation) const
{
    return !_autoConnectExclusions.value(systemLocation.trimmed()).expired();
}
