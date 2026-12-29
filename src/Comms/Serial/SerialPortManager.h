#pragma once

#include <chrono>
#include <functional>
#include <memory>
#include <optional>

#include <QtCore/QElapsedTimer>
#include <QtCore/QHash>
#include <QtCore/QMap>
#include <QtCore/QObject>
#include <QtCore/QSet>
#include <QtCore/QStringList>
#include <QtQmlIntegration/qqmlintegration.h>

#include "QGCSerialPortInfo.h"

/// Shared serial inventory and exclusive claims. Called on the application thread.
class SerialPortManager : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Managed by QGroundControl")

    friend class GPSReceiverConnectionPolicyTest;
    friend class LinkManagerTest;
    friend class SerialPortManagerTest;

    // clang-format off
    Q_PROPERTY(QStringList serialBaudRates READ supportedBaudRates CONSTANT)

    Q_PROPERTY(QStringList serialPorts READ serialPorts NOTIFY serialPortsChanged)
    // clang-format on

public:
    struct Port
    {
        QString systemLocation = {};
        QString portName = {};
        QGCSerialPortInfo::BoardType_t boardType = QGCSerialPortInfo::BoardTypeUnknown;
        QString boardName = {};
        bool bootloader = false;
        /// Shared by interfaces of a USB device. Linux falls back to the current USB parent path when
        /// there is no serial number. Empty when identity is unavailable.
        QString physicalDeviceId = {};
        QString description = {};
        QString displayName = {};
        /// Finds the port again once its device has been replugged, which gives it another system location. Empty
        /// where the platform has no such name. Devices of a kind that report the same serial number, or none,
        /// share theirs.
        QString stableName = {};
        /// Whether the port can be set to hardware flow control. On Android the driver of a USB device may have
        /// none, and its port then refuses the setting.
        bool hardwareFlowControl = true;

        /// Whether @a name is the port's system location, port name or stable name.
        bool hasName(const QString& name) const { return !name.isEmpty() && (name == systemLocation || name == portName || name == stableName); }
    };

    struct Reservation
    {
        /// The reserved device: for a link to one (see linkTarget()), the device that it led to when it was reserved.
        QString systemLocation;
        /// What holds the port, in words for the user; empty when the holder gave none.
        QString owner = {};
    };

    using ReservationPtr = std::shared_ptr<const Reservation>;
    using Enumerator = std::function<QList<Port>()>;

    /// How long a newly listed port settles before automatic connection opens it.
#ifdef Q_OS_WIN
    // Allow the bootloader to finish before opening a new Windows device.
    static constexpr std::chrono::milliseconds NEW_PORT_SETTLE_DELAY{6000};
#else
    static constexpr std::chrono::milliseconds NEW_PORT_SETTLE_DELAY{1000};
#endif

    explicit SerialPortManager(QObject* parent = nullptr, Enumerator enumerator = {});
    static SerialPortManager* instance();

    /// Whether @a port is the first interface listed of its physical device, which this records in @a seenDevices.
    /// A port without a device identity is always primary.
    static bool isPrimaryInterface(const Port& port, QSet<QString>& seenDevices);

    /// See Port::physicalDeviceId
    static QString physicalDeviceId(const QSerialPortInfo& info);

    QList<Port> availablePorts();
    /// As availablePorts(), without reusing a scan made less than a second ago.
    void rescan();
    QString displayName(const QString& systemLocation);

    QStringList serialPorts() const { return _serialPorts; }

    static QStringList supportedBaudRates();
    /// Where the path @a name leads once its links are followed, when that is somewhere else: the port that a
    /// link such as /dev/serial/by-id/usb-ArduPilot_Pixhawk6X_<serial>-if00 or a udev alias points to. A port is
    /// found by such a path as by its own names. A name that is not a path is one in /dev, as QSerialPort opens
    /// it: serial/by-id/... is /dev/serial/by-id/.... Empty when @a name is not such a path, or leads nowhere.
    /// Only on Linux.
    static QString linkTarget(const QString& name);
    /// The device that @a name opens now: where it leads if it is a link (see linkTarget()), else the name itself.
    static QString deviceLocation(const QString& name);
    /// The links in @a directory that lead to listed ports, such as the ones udev makes in /dev/serial/by-id, which
    /// are named after each USB device's maker, product and serial number. Only on Linux.
    QStringList portLinks(const QString& directory = QStringLiteral("/dev/serial/by-id")) const;
    /// A link to a device is reserved as the device that it leads to now, which the reservation then holds even if
    /// the link is pointed at another one.
    ReservationPtr reservePort(const QString& systemLocation, const QString& owner = {});
    bool canReservePort(const QString& systemLocation) const;
    bool isPortReserved(const QString& systemLocation) const;
    /// The owner the port is reserved with; empty when it is not reserved or its holder gave none.
    QString reservationOwner(const QString& systemLocation) const;
    /// Whether both names are of one listed port, or are the same name.
    bool isSamePort(const QString& first, const QString& second) const;
    /// The name for a saved configuration to keep of the listed port with this system location or port name: the
    /// port's stable name if it has one that no other listed port shares, else its system location. Any other
    /// name is returned as it is.
    QString persistentName(const QString& name) const;
    /// The only listed port with this name, whichever of its names that is. None when no listed port has the name,
    /// or when several share it as their stable name.
    std::optional<Port> port(const QString& name) const;
    /// The listed device reports a serial number that distinguishes it from every other listed port.
    bool hasUniqueSerialNumber(const QString& name) const;

    /// Whether QGC has the user's permission to open the port, or needs none. Android alone has such a
    /// permission, for the device of a USB port: such a port has access only while its device is attached and
    /// the user has let QGC open it.
    bool hasAccess(const QString& name) const;
    /// Asks the user to let QGC open the port, and returns whether it did. It does not for a port that has access
    /// already, that takes no permission, or whose device is not attached. The user answers later, and the port
    /// does not open until then; a scan of the ports follows a grant. Opening a port asks by itself, once for
    /// each time its device is attached. This asks whenever it is called, also after a denial, so call it only
    /// for a connection that the user has asked for.
    bool requestAccess(const QString& name);
    /// Whether the user has refused to let QGC open the port, and has not been asked again since. A scan of the
    /// ports follows a refusal, as it follows a grant.
    bool accessDenied(const QString& name) const;

    /// Routing exclusions survive reconnects without marking the hardware occupied.
    ReservationPtr excludeFromAutoConnect(const QString& systemLocation);
    bool canAutoConnectPort(const QString& systemLocation) const;
    bool isAutoConnectExcluded(const QString& systemLocation) const;

signals:
    void serialPortsChanged();
    /// Emitted only after a fresh scan, with every name of the ports it lists.
    void portsEnumerated(const QStringList& availablePorts);

private:
    static QList<Port> _enumeratePorts();
#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
    static QString _usbDevicePath(const QString& sysTtyPath);
#endif
    static bool _hasPlatformAccess(const QString& name);
    static bool _requestPlatformAccess(const QString& name);
    static bool _platformAccessDenied(const QString& name);
    /// The only listed port with this name, or null. A stable name that several listed ports share stands for
    /// none of them: the first one found could be on another vehicle than the one that was meant. A name that
    /// is none of a port's names may be a link to it (see linkTarget()).
    const Port* _portNamed(const QString& name) const;
    /// The system location of the listed port with this name, or the device that the name opens if it stands for no
    /// listed port.
    QString _systemLocation(const QString& name) const;
    /// The live reservation of the port with this name, under whichever of the port's names it was made.
    ReservationPtr _reservationOf(const QString& name) const;

    struct ReservedPort
    {
        std::weak_ptr<const Reservation> reservation;
        /// Where the port was when a scan last found it by the name that it is reserved by. It still finds the
        /// reservation once that name has come to stand for several ports, and so for none.
        QString listedLocation;
    };
    Enumerator _enumerator;
    /// What hasAccess(), requestAccess() and accessDenied() answer with. Tests replace them, as they do the
    /// enumerator.
    std::function<bool(const QString& name)> _hasAccess = &_hasPlatformAccess;
    std::function<bool(const QString& name)> _requestAccess = &_requestPlatformAccess;
    std::function<bool(const QString& name)> _accessDenied = &_platformAccessDenied;
    QList<Port> _ports;
    QStringList _serialPorts;
    QElapsedTimer _scanTimer;
    QHash<QString, ReservedPort> _reservations;
    QHash<QString, std::weak_ptr<const Reservation>> _autoConnectExclusions;
};

/// Ports a scan lists for the first time wait SerialPortManager::NEW_PORT_SETTLE_DELAY before automatic connection
/// opens them. Times are microseconds of one monotonic clock.
class SerialPortSettleTracker
{
    friend class LinkManagerTest;
    friend class SerialAutoConnectTest;

public:
    /// Records @a port as listed at @a nowUs; true once it has been listed for the settle delay.
    bool settled(const QString& port, quint64 nowUs)
    {
        const auto it = _deadlinesUs.constFind(port);
        if (it == _deadlinesUs.cend()) {
            _deadlinesUs.insert(port, nowUs + std::chrono::duration_cast<std::chrono::microseconds>(SerialPortManager::NEW_PORT_SETTLE_DELAY).count());
            return false;
        }
        return nowUs >= *it;
    }

    bool contains(const QString& port) const { return _deadlinesUs.contains(port); }

    bool isEmpty() const { return _deadlinesUs.isEmpty(); }

    void remove(const QString& port) { _deadlinesUs.remove(port); }

    /// Forgets the ports @a forget returns true for.
    template <typename Predicate>
    void removeIf(Predicate forget)
    {
        _deadlinesUs.removeIf([&forget](const auto& it) { return forget(it.key()); });
    }

    void clear() { _deadlinesUs.clear(); }

private:
    QMap<QString, quint64> _deadlinesUs;
};
