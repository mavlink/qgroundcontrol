#include "BluetoothConfigurationTest.h"

#include <functional>
#include <memory>
#include <utility>

#include <QtBluetooth/QBluetoothAddress>
#include <QtBluetooth/QBluetoothDeviceInfo>
#include <QtCore/QMetaProperty>
#include <QtCore/QRegularExpression>
#include <QtCore/QSettings>
#include <QtTest/QSignalSpy>

#include "BluetoothConfiguration.h"
#include "LinkConfiguration.h"
#include "LinkManager.h"

void BluetoothConfigurationTest::_testConstruction()
{
    BluetoothConfiguration config("TestBT_construct");

    QCOMPARE(config.type(), LinkConfiguration::TypeBluetooth);
    QCOMPARE(config.mode(), BluetoothConfiguration::BluetoothMode::ModeClassic);
    QVERIFY(!config.scanning());
}

void BluetoothConfigurationTest::_testCopyConstruction()
{
    BluetoothConfiguration original("TestBT_copyOrig");
    original.setMode(BluetoothConfiguration::BluetoothMode::ModeLowEnergy);

    const QString testUuid = QStringLiteral("{6e400001-b5a3-f393-e0a9-e50e24dcca9e}");
    original.setServiceUuid(testUuid);

    BluetoothConfiguration copy(&original);

    QCOMPARE(copy.mode(), BluetoothConfiguration::BluetoothMode::ModeLowEnergy);
    QCOMPARE(copy.serviceUuid(), testUuid);
}

void BluetoothConfigurationTest::_testFactoryCreateAndDuplicate()
{
    std::unique_ptr<LinkConfiguration> created(LinkConfiguration::createSettings(LinkConfiguration::TypeBluetooth, "TestBT_factoryCreate"));
    QVERIFY(created);
    QCOMPARE(created->type(), LinkConfiguration::TypeBluetooth);

    auto* createdBluetoothConfig = qobject_cast<BluetoothConfiguration*>(created.get());
    QVERIFY(createdBluetoothConfig);

    createdBluetoothConfig->setMode(BluetoothConfiguration::BluetoothMode::ModeLowEnergy);
    createdBluetoothConfig->setServiceUuid(QStringLiteral("{0000ffe0-0000-1000-8000-00805f9b34fb}"));

    std::unique_ptr<LinkConfiguration> duplicate(LinkConfiguration::duplicateSettings(created.get()));
    QVERIFY(duplicate);
    QCOMPARE(duplicate->type(), LinkConfiguration::TypeBluetooth);

    auto* duplicateBluetoothConfig = qobject_cast<BluetoothConfiguration*>(duplicate.get());
    QVERIFY(duplicateBluetoothConfig);
    QCOMPARE(duplicateBluetoothConfig->mode(), createdBluetoothConfig->mode());
    QCOMPARE(duplicateBluetoothConfig->serviceUuid(), createdBluetoothConfig->serviceUuid());
}

void BluetoothConfigurationTest::_testModeGetSet()
{
    BluetoothConfiguration config("TestBT_mode");
    QSignalSpy spy(&config, &BluetoothConfiguration::modeChanged);

    QCOMPARE(config.mode(), BluetoothConfiguration::BluetoothMode::ModeClassic);

    config.setMode(BluetoothConfiguration::BluetoothMode::ModeLowEnergy);
    QCOMPARE(config.mode(), BluetoothConfiguration::BluetoothMode::ModeLowEnergy);
    QCOMPARE(spy.count(), 1);

    // Setting same mode should not emit
    config.setMode(BluetoothConfiguration::BluetoothMode::ModeLowEnergy);
    QCOMPARE(spy.count(), 1);
}

void BluetoothConfigurationTest::_testBleUuidGetSet()
{
    BluetoothConfiguration config("TestBT_uuid");
    QSignalSpy serviceSpy(&config, &BluetoothConfiguration::serviceUuidChanged);
    QSignalSpy readSpy(&config, &BluetoothConfiguration::readUuidChanged);
    QSignalSpy writeSpy(&config, &BluetoothConfiguration::writeUuidChanged);

    // Defaults are Nordic UART
    QVERIFY(!config.serviceUuid().isEmpty());
    QVERIFY(!config.readUuid().isEmpty());
    QVERIFY(!config.writeUuid().isEmpty());

    const QString newUuid = QStringLiteral("{0000ffe0-0000-1000-8000-00805f9b34fb}");
    config.setServiceUuid(newUuid);
    QCOMPARE(config.serviceUuid(), newUuid);
    QCOMPARE(serviceSpy.count(), 1);

    config.setReadUuid(newUuid);
    QCOMPARE(config.readUuid(), newUuid);
    QCOMPARE(readSpy.count(), 1);

    config.setWriteUuid(newUuid);
    QCOMPARE(config.writeUuid(), newUuid);
    QCOMPARE(writeSpy.count(), 1);
}

void BluetoothConfigurationTest::_testBluetoothAvailabilityConsistency()
{
    QCOMPARE(BluetoothConfiguration::isBluetoothAvailable(), LinkManager::isBluetoothAvailable());
}

void BluetoothConfigurationTest::_testSettingsRoundtrip()
{
    QSettings settings;
    const QString root = QStringLiteral("BluetoothConfigTest");

    {
        BluetoothConfiguration config("TestBT_save");
        config.setMode(BluetoothConfiguration::BluetoothMode::ModeLowEnergy);

        const QString uuid = QStringLiteral("{0000ffe0-0000-1000-8000-00805f9b34fb}");
        config.setServiceUuid(uuid);

        config.saveSettings(settings, root);
    }

    {
        BluetoothConfiguration config("TestBT_load");
        config.loadSettings(settings, root);

        QCOMPARE(config.mode(), BluetoothConfiguration::BluetoothMode::ModeLowEnergy);
        QCOMPARE(config.serviceUuid(), QStringLiteral("{0000ffe0-0000-1000-8000-00805f9b34fb}"));
    }

    settings.remove(root);
}

void BluetoothConfigurationTest::_testSelectAdapterInvalidAddress()
{
    BluetoothConfiguration config("TestBT_invalid");
    QSignalSpy errorSpy(&config, &BluetoothConfiguration::errorOccurred);

    config.selectAdapter(QString());
    QCOMPARE(errorSpy.count(), 1);
    QVERIFY(errorSpy.first().first().toString().contains("Invalid"));

    errorSpy.clear();
    config.selectAdapter(QStringLiteral("not-a-bt-address"));
    QCOMPARE(errorSpy.count(), 1);
}

void BluetoothConfigurationTest::_testBleAddressRotationUpdatesSelectedDevice()
{
    qRegisterMetaType<QBluetoothDeviceInfo>("QBluetoothDeviceInfo");

    BluetoothConfiguration config("TestBT_bleRotate");
    config.setMode(BluetoothConfiguration::BluetoothMode::ModeLowEnergy);

    QSignalSpy deviceSpy(&config, &BluetoothConfiguration::deviceChanged);
    QSignalSpy selectedRssiSpy(&config, &BluetoothConfiguration::selectedRssiChanged);

    const QBluetoothAddress address1(QStringLiteral("11:22:33:44:55:66"));
    const QBluetoothAddress address2(QStringLiteral("AA:BB:CC:DD:EE:FF"));
    QVERIFY(!address1.isNull());
    QVERIFY(!address2.isNull());

    QBluetoothDeviceInfo firstInfo(address1, QStringLiteral("BLEDevice"), 0);
    firstInfo.setCoreConfigurations(QBluetoothDeviceInfo::LowEnergyCoreConfiguration);
    firstInfo.setRssi(-70);

    QBluetoothDeviceInfo rotatedInfo(address2, QStringLiteral("BLEDevice"), 0);
    rotatedInfo.setCoreConfigurations(QBluetoothDeviceInfo::LowEnergyCoreConfiguration);
    rotatedInfo.setRssi(-60);

    QVERIFY(QMetaObject::invokeMethod(&config, "_deviceDiscovered", Qt::DirectConnection, Q_ARG(QBluetoothDeviceInfo, firstInfo)));

    QVariantList model = config.devicesModel();
    QCOMPARE(model.size(), 1);
    QCOMPARE(model.first().toMap().value("address").toString(), address1.toString());

    config.setDeviceByAddress(address1.toString());
    QCOMPARE(config.address(), address1.toString());

    deviceSpy.clear();
    selectedRssiSpy.clear();

    QVERIFY(QMetaObject::invokeMethod(&config, "_deviceDiscovered", Qt::DirectConnection, Q_ARG(QBluetoothDeviceInfo, rotatedInfo)));

    model = config.devicesModel();
    QCOMPARE(model.size(), 1);
    QCOMPARE(model.first().toMap().value("address").toString(), address2.toString());
    QCOMPARE(config.address(), address2.toString());
    QCOMPARE(deviceSpy.count(), 1);
    QCOMPARE(selectedRssiSpy.count(), 1);
}

void BluetoothConfigurationTest::_testAdapterDiscoverablePropertyMeta()
{
    BluetoothConfiguration config("TestBT_discoverableMeta");

    const QMetaObject* meta = config.metaObject();
    const int propertyIndex = meta->indexOfProperty("adapterDiscoverable");
    QVERIFY(propertyIndex >= 0);

    const QMetaProperty property = meta->property(propertyIndex);
    QVERIFY(property.isValid());
    QCOMPARE(QString::fromLatin1(property.typeName()), QStringLiteral("bool"));
    QVERIFY(property.hasNotifySignal());
    QCOMPARE(QString::fromLatin1(property.notifySignal().name()), QStringLiteral("adapterStateChanged"));
}

void BluetoothConfigurationTest::_testDestroyDuringAsyncRefresh()
{
    auto config = std::make_unique<BluetoothConfiguration>(QStringLiteral("Async refresh"));
    config->getAllAvailableAdapters();
    QVERIFY(config->_adapterWatcher);
    const auto watcher = config->_adapterWatcher;
    const auto refresh = watcher->future();
    config.reset();
    QVERIFY(!watcher);
    QVERIFY(refresh.isFinished());
}

void BluetoothConfigurationTest::_testDiscoveryModes_data()
{
    QTest::addColumn<bool>("lowEnergy");
    QTest::addColumn<int>("capabilities");
    QTest::addColumn<bool>("accepted");
    for (const bool ble : {false, true}) {
        const char* mode = ble ? "BLE-" : "classic-";
        QTest::addRow("%sunknown", mode) << ble << int(QBluetoothDeviceInfo::UnknownCoreConfiguration) << true;
        QTest::addRow("%sclassic", mode) << ble << int(QBluetoothDeviceInfo::BaseRateCoreConfiguration) << !ble;
        QTest::addRow("%sBLE", mode) << ble << int(QBluetoothDeviceInfo::LowEnergyCoreConfiguration) << ble;
        QTest::addRow("%sdual", mode) << ble << int(QBluetoothDeviceInfo::BaseRateAndLowEnergyCoreConfiguration) << true;
    }
}

void BluetoothConfigurationTest::_testDiscoveryModes()
{
    QFETCH(bool, lowEnergy);
    QFETCH(int, capabilities);
    QFETCH(bool, accepted);
    const QBluetoothAddress address(QStringLiteral("00:11:22:AA:BB:CC"));
    QBluetoothDeviceInfo unknown(address, QStringLiteral("Receiver"), 0);
    unknown.setRssi(-65);
    QBluetoothDeviceInfo known(address, capabilities == QBluetoothDeviceInfo::BaseRateCoreConfiguration ? QString() : unknown.name(), 0);
    known.setCoreConfigurations(QBluetoothDeviceInfo::CoreConfigurations::fromInt(capabilities));
    known.setRssi(capabilities == QBluetoothDeviceInfo::UnknownCoreConfiguration ? -65 : 0);
    for (const bool update : {false, true}) {
        BluetoothConfiguration config(QStringLiteral("Discovery"));
        if (lowEnergy) {
            config.setMode(BluetoothConfiguration::BluetoothMode::ModeLowEnergy);
        }
        const auto report = [&](const QBluetoothDeviceInfo& info) {
            if (update) {
                config._deviceUpdated(info, QBluetoothDeviceInfo::Field::RSSI);
            } else {
                config._deviceDiscovered(info);
            }
        };
        QSignalSpy changed(&config, &BluetoothConfiguration::devicesModelChanged);
        report(known);
        QCOMPARE(config.devicesModel().size(), accepted ? 1 : 0);
        QCOMPARE(changed.size(), accepted ? 1 : 0);
        if (accepted) {
            const auto entry = config.devicesModel().first().toMap();
            QCOMPARE(entry.value("address").toString(), address.toString());
            QCOMPARE(entry.value("name").toString(), known.name());
            QCOMPARE(entry.contains("rssi"), known.rssi() != 0);
        }
        config._deviceDiscovered(unknown);
        QCOMPARE(config.devicesModel().size(), 1);
        report(known);
        QCOMPARE(config.devicesModel().size(), accepted ? 1 : 0);
    }
}

void BluetoothConfigurationTest::_testPartialDeviceUpdates()
{
    using Field = QBluetoothDeviceInfo::Field;
    const QBluetoothAddress address(QStringLiteral("00:11:22:AA:BB:CC"));
    BluetoothConfiguration config(QStringLiteral("Updates"));
    QBluetoothDeviceInfo original(address, QStringLiteral("Survey receiver"), 0);
    original.setRssi(-70);
    original.setManufacturerData(1, "original");
    config._deviceDiscovered(original);
    config.setDeviceByAddress(address.toString());
    QSignalSpy rssi(&config, &BluetoothConfiguration::selectedRssiChanged);

    QBluetoothDeviceInfo update(address, QString(), 0);
    update.setRssi(-40);
    config._deviceUpdated(update, Field::RSSI);
    QCOMPARE(config.selectedRssi(), -40);
    QCOMPARE(rssi.size(), 1);
    QCOMPARE(config.devicesModel().first().toMap().value("name").toString(), original.name());

    const QBluetoothUuid service(quint16(0x1800));
    update.setRssi(-80);
    update.setManufacturerData(2, "extra");
    update.setServiceData(service, "service");
    config._deviceUpdated(update, QBluetoothDeviceInfo::Fields(Field::ManufacturerData) | Field::ServiceData);
    QCOMPARE(rssi.size(), 1);
    config.setDeviceByAddress(address.toString());
    QCOMPARE(config.selectedRssi(), -40);
    QCOMPARE(config.device().manufacturerData(1), QByteArray("original"));
    QCOMPARE(config.device().manufacturerData(2), QByteArray("extra"));
    QCOMPARE(config.device().serviceData(service), QByteArray("service"));

    config._deviceUpdated(update, Field::All);
    config.setDeviceByAddress(address.toString());
    QCOMPARE(config.selectedRssi(), -80);
    QVERIFY(config.device().manufacturerData(1).isEmpty());
    QVERIFY(config.device().name().isEmpty());

    rssi.clear();
    update.setCoreConfigurations(QBluetoothDeviceInfo::LowEnergyCoreConfiguration);
    config._deviceUpdated(update, Field::RSSI);
    QVERIFY(config.devicesModel().isEmpty());
    QCOMPARE(config.selectedRssi(), 0);
    QCOMPARE(rssi.size(), 1);
}

void BluetoothConfigurationTest::_testCancelledScanPermission()
{
    QList<std::function<void(bool)>> answers;
    BluetoothConfiguration config(QStringLiteral("Discovery"), nullptr, [&](QObject*, std::function<void(bool)> answer) { answers.append(std::move(answer)); });
    QSignalSpy errors(&config, &BluetoothConfiguration::errorOccurred);
    config.startScan();
    config.startScan();
    QCOMPARE(answers.size(), 1);
    QVERIFY(config.scanning());
    config.stopScan();
    QVERIFY(!config.scanning());
    config.startScan();
    QCOMPARE(answers.size(), 2);
    answers[0](true);
    QVERIFY(config.scanning());
    QVERIFY(!config._deviceDiscoveryAgent);
    answers[1](false);
    QVERIFY(!config.scanning());
    QCOMPARE(errors.size(), 1);
    QVERIFY(!config._deviceDiscoveryAgent);
}

void BluetoothConfigurationTest::_testScanPowerUp_data()
{
    QTest::addColumn<QString>("outcome");
    for (const auto* outcome : {"ready", "delayed", "cancelled", "powered-off", "error", "timeout"}) {
        QTest::newRow(outcome) << QString::fromLatin1(outcome);
    }
}

void BluetoothConfigurationTest::_testScanPowerUp()
{
    QFETCH(QString, outcome);
    struct Scan : BluetoothConfiguration
    {
        Scan()
            : BluetoothConfiguration(QStringLiteral("Discovery"), nullptr, [](QObject*, auto answer) { answer(true); })
        {}

        bool _requestScanPower() override { return needsPower; }
        void _startDeviceDiscovery() override { ++starts; }
        bool needsPower = true;
        int starts = 0;
    } scan;
    QSignalSpy errors(&scan, &BluetoothConfiguration::errorOccurred);
    scan.needsPower = outcome != QStringLiteral("ready");
    scan.startScan();
    scan.startScan();
    QVERIFY(scan.scanning());
    QVERIFY(!scan.scanCompleted());
    QCOMPARE(scan.starts, scan.needsPower ? 0 : 1);
    const auto id = scan._scanRequest;
    if (outcome == QStringLiteral("cancelled")) {
        scan.stopScan();
    } else if (outcome == QStringLiteral("powered-off")) {
        scan._onHostModeStateChanged(QBluetoothLocalDevice::HostPoweredOff);
    } else if (outcome == QStringLiteral("error")) {
        expectLogMessage("Comms.Bluetooth.BluetoothConfiguration", QtWarningMsg, QRegularExpression(QStringLiteral("Local Bluetooth device error")));
        scan._onLocalDeviceErrorOccurred(QBluetoothLocalDevice::UnknownError);
        verifyExpectedLogMessage();
    } else if (outcome == QStringLiteral("timeout")) {
        scan._scanPowerTimeout(id);
    }

    // A later mode change cannot restart a cancelled or failed scan, or start a second discovery.
    scan._onHostModeStateChanged(QBluetoothLocalDevice::HostConnectable);
    scan._onHostModeStateChanged(QBluetoothLocalDevice::HostDiscoverable);
    const bool success = outcome == QStringLiteral("ready") || outcome == QStringLiteral("delayed");
    QCOMPARE(scan.starts, success ? 1 : 0);
    QCOMPARE(scan.scanning(), success);
    QCOMPARE(errors.size(), success || outcome == QStringLiteral("cancelled") ? 0 : 1);
    scan._onDiscoveryFinished();
    QCOMPARE(scan.scanCompleted(), success);
    QVERIFY(!scan.scanning());

    scan.needsPower = true;
    scan.startScan();
    scan._scanPowerTimeout(id);
    QVERIFY(scan.scanning());
    QVERIFY(!scan.scanCompleted());
    scan.stopScan();
}

void BluetoothConfigurationTest::_testSetDeviceInfoSelectsUnscannedDevice()
{
    BluetoothConfiguration config("TestBT_setDeviceInfo");
    QSignalSpy deviceSpy(&config, &BluetoothConfiguration::deviceChanged);

    // A device known by its address is selected without a scan having listed it.
    const QBluetoothAddress address(QStringLiteral("12:34:56:78:9A:BC"));
    config.setDeviceInfo(QBluetoothDeviceInfo(address, QStringLiteral("Receiver"), 0));

    QCOMPARE(deviceSpy.count(), 1);
    QCOMPARE(config.device().address(), address);
    QCOMPARE(config.deviceName(), QStringLiteral("Receiver"));
    QVERIFY(config.devicesModel().isEmpty());
    QVERIFY(!config.scanning());
}

UT_REGISTER_TEST(BluetoothConfigurationTest, TestLabel::Unit, TestLabel::Comms)
