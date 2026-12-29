#pragma once

#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QVariantList>
#include <QtQmlIntegration/qqmlintegration.h>

/// A Bluetooth device a scan found.
struct GPSBluetoothDevice
{
    Q_GADGET
    QML_VALUE_TYPE(gpsBluetoothDevice)

    // clang-format off
    Q_PROPERTY(QString address MEMBER address FINAL)
    Q_PROPERTY(QString name    MEMBER name    FINAL)
    // clang-format on

public:
    /// As the receiver configuration holds it.
    QString address;
    /// Chosen by the device, so not to be shown as rich text; can be empty.
    QString name;

    bool operator==(const GPSBluetoothDevice&) const = default;
};

/// The Classic Bluetooth devices near the computer, for the device pickers of both receivers.
class GPSBluetoothDiscovery : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by GPSReceiver")

    // clang-format off
    Q_PROPERTY(QList<GPSBluetoothDevice> devices       READ devices       NOTIFY devicesChanged  FINAL)
    Q_PROPERTY(bool                      scanning      READ scanning      NOTIFY scanningChanged FINAL)
    Q_PROPERTY(bool                      scanCompleted READ scanCompleted NOTIFY scanningChanged FINAL)
    // clang-format on

public:
    /// Scans with the application's Bluetooth link configuration.
    [[nodiscard]] static GPSBluetoothDiscovery* createSystem(QObject* parent);

    /// Those with a usable address, by name.
    const QList<GPSBluetoothDevice>& devices() const { return _devices; }

    virtual bool scanning() const = 0;
    /// The last scan ran to its end.
    virtual bool scanCompleted() const = 0;
    Q_INVOKABLE virtual void startScan() = 0;
    Q_INVOKABLE virtual void stopScan() = 0;

signals:
    void devicesChanged();
    void scanningChanged();
    void errorOccurred(const QString& error);

protected:
    using QObject::QObject;

    /// @a found is what BluetoothConfiguration::devicesModel() lists.
    void setFound(const QVariantList& found);

private:
    QList<GPSBluetoothDevice> _devices;
};
