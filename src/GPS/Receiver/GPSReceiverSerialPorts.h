#pragma once

#include <functional>
#include <memory>

#include <QtCore/QHash>
#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtQmlIntegration/qqmlintegration.h>

#include "GPSReceiverConnector.h"

class SerialPortManager;

/// A serial device the receiver settings offer.
struct GPSSerialPortEntry
{
    Q_GADGET
    QML_VALUE_TYPE(gpsSerialPortEntry)
    QML_STRUCTURED_VALUE

    // clang-format off
    Q_PROPERTY(QString value MEMBER value FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    // clang-format on

public:
    /// The name the device setting stores for the port.
    QString value;
    /// What the picker shows.
    QString label;

    bool operator==(const GPSSerialPortEntry&) const = default;
};

/// The serial ports as one GPSReceiver sees them: which device a saved name means, whether it may be opened, and what
/// the settings call it. Knows nothing of the session or the configuration. Builds without serial links have no ports.
class GPSReceiverSerialPorts : public QObject
{
    Q_OBJECT

public:
    using TransportFactory = std::function<std::unique_ptr<GPSTransport>(const QString& location, GPSCancelToken cancelToken)>;

    /// Without a @a manager no port is available.
    explicit GPSReceiverSerialPorts(SerialPortManager* manager, QObject* parent = nullptr);

    static bool supported();
    /// The application's serial rates that a receiver accepts as an explicit rate; empty without serial links.
    static QList<int> baudRates();

    /// Replaces SerialGPSTransport in the sessions started from now on.
    void setTransportFactory(TransportFactory factory) { _transportFactory = std::move(factory); }

    /// Where udev keeps the by-id and by-path links.
    void setUsbLinkDirectory(const QString& directory) { _usbLinkDirectory = directory; }

    void scan();
    /// As scan(), without reusing a recent one.
    void rescan();

    // GPSReceiverConnector documents these four.
    bool available(const QString& device) const;
    QString label(const QString& device) const;
    bool allowed(const QString& device) const;
    GPSSerialClaim claim(const QString& device);

    /// See SerialPortManager::requestAccess().
    bool requestAccess(const QString& device);
    /// The system location of the listed port that @a device names, which a session opens, claims and shows; the
    /// name itself while no port is listed by it.
    QString location(const QString& device) const;
    /// Tells the device at @a location from another one that takes its place; empty when none is listed there.
    QString identity(const QString& location) const;
    /// The name to save the port by, which finds it again once it is replugged where the port has one.
    QString persistentName(const QString& device) const;
    /// What the receiver family detected on @a device is remembered by; empty without serial ports.
    QString detectionSource(const QString& device) const;
    bool samePort(const QString& first, const QString& second) const;
    /// Whether @a device names the port at @a location, or another interface of its USB device.
    bool sameDevice(const QString& device, const QString& location) const;
    bool hasUniqueSerialNumber(const QString& device) const;
    /// Whether @a device is a USB link that several receivers share, now or earlier, and so may lead to any of them.
    bool sharedUsbLink(const QString& device) const;
    /// Whether @a device is on a board known to be something other than an RTK receiver.
    bool otherBoard(const QString& device) const;
    /// Eligible RTK ports but those @a excluded is true for; @a pending stays eligible while it is reserved.
    QStringList rtkReceiverPorts(const QString& pending, const std::function<bool(const QString& location)>& excluded) const;
    /// Opens the port at @a location and holds @a claim as long as the factory or a copy of it exists.
    GPSReceiverWorker::TransportFactory transportFactory(const QString& location, GPSSerialClaim claim) const;

    const QList<GPSSerialPortEntry>& entries() const { return _entries; }

    /// Builds the picker's entries from the last scan, with @a savedDevice as the saved name. True when they changed.
    bool updateEntries(const QString& savedDevice);

signals:
    /// A fresh scan listed @a devices, by every name of each.
    void enumerated(const QStringList& devices);

private:
    const QPointer<SerialPortManager> _ports;
    TransportFactory _transportFactory;
    QString _usbLinkDirectory = QStringLiteral("/dev/serial");
    /// The claims made here, by system location, which never mark their port as in use, even while a retired
    /// session's worker still holds one.
    QHash<QString, std::weak_ptr<const void>> _claims;
    QList<GPSSerialPortEntry> _entries;
};
