#include "GPSPositionReceiverTest.h"

#include <memory>

#include <QtCore/QRegularExpression>
#include <QtGui/QFontMetricsF>
#include <QtQuick/QQuickItem>

#include "Fact.h"
#include "GPSManager.h"
#include "GPSReceiver.h"
#include "GPSReceiverFactGroup.h"
#include "GPSSettingsBindings.h"
#include "PositionReceiverSettings.h"
#include "RTKSettings.h"
#include "Receiver/Support/GPSReceiverTestSupport.h"
#include "Receiver/Support/ScriptedBluetooth.h"
#include "Receiver/Support/ScriptedReceiverWorker.h"
#include "SettingsManager.h"
#include "Support/GPSQmlTestHelpers.h"

using namespace GPSTest;

namespace {

/// The Position Receiver section over settings of its own and a scripted receiver that follows them, as the
/// application's position receiver follows the application's. The settings start as a new installation has them.
struct Section
{
    explicit Section(GPSReceiverBluetooth* bluetooth = nullptr)
        : scripted(nullptr, {.positionOnly = true, .bluetooth = bluetooth})
    {
        GPSSettingsBindings::bindPositionReceiver(&settings, &receiver);
    }

    // Scripted workers never run, so the receiver's shutdown is what deletes those of its ended sessions.
    ~Section() { receiver.shutdown(); }

    Section(const Section&) = delete;
    Section& operator=(const Section&) = delete;

    /// Creates the section; false on failure, with the reason in the engine's lastError().
    [[nodiscard]] bool create()
    {
        item = engine.create(GPSTest::sourceQmlUrl(QStringLiteral("GPS/Qml/Receiver/GPSPositionReceiver.qml")),
                             {{QStringLiteral("receiver"), QVariant::fromValue(&receiver)}, {QStringLiteral("settings"), QVariant::fromValue(&settings)}});
        return item != nullptr;
    }

    template <typename T = QQuickItem>
    T* find(const char* name) const
    {
        return item->findChild<T*>(QString::fromLatin1(name));
    }

    /// The section shows the control @a name.
    bool shows(const char* name) const
    {
        const QQuickItem* const control = find(name);
        return control && control->isVisible();
    }

    /// Selects a receiver on a TCP address, which scripted workers never open.
    void useTcp()
    {
        settings.connectionType()->setRawValue(RTKSettings::Tcp);
        settings.tcpHost()->setRawValue(QStringLiteral("position.test"));
        settings.tcpPort()->setRawValue(2102);
    }

    PositionReceiverSettings settings;
    ScriptedGPSReceiver scripted;
    GPSReceiver& receiver = scripted.receiver;
    GPSTest::QmlEngine engine;
    std::unique_ptr<QObject> item;
};

}  // namespace

void GPSPositionReceiverTest::_showsConnectionOnceInUse()
{
    Section section;
    QVERIFY2(section.create(), qPrintable(section.engine.lastError()));
    auto* const toggle = section.find("positionReceiverEnabled");
    QVERIFY(toggle);

    // Out of use, as a new installation has it, the section is its switch: there is nothing to connect.
    QVERIFY(toggle->isVisible());
    QVERIFY(!toggle->property("checked").toBool());
    for (const char* control : {"positionReceiverSendCorrections", "positionReceiverConnectionType", "positionReceiverTcpHost", "positionReceiverTcpPort",
                                "positionReceiverUdpPort", "positionReceiverSerialPort", "positionReceiverOutputNote"}) {
        QVERIFY2(!section.shows(control), control);
    }
    QVERIFY(!section.find("positionReceiverStatus"));
    QVERIFY(!section.find("positionReceiverConnectButton"));

    // The switch puts the receiver in use: its connection, its status with Connect appear.
    QVERIFY(QMetaObject::invokeMethod(toggle, "click"));
    QVERIFY(section.settings.enabled()->rawValue().toBool());
    QVERIFY(section.receiver.configuration().autoConnect);
    QVERIFY(section.shows("positionReceiverConnectionType"));
    QVERIFY(section.shows("positionReceiverOutputNote"));
    QVERIFY(section.shows("positionReceiverStatus"));
    QVERIFY(section.shows("positionReceiverConnectButton"));

    // Each connection has its own fields. Without serial links a serial selection connects over TCP.
    const bool serial = section.receiver.serialSupported();
    section.settings.connectionType()->setRawValue(RTKSettings::Serial);
    QCOMPARE(section.shows("positionReceiverSerialPort"), serial);
    QCOMPARE(section.shows("positionReceiverTcpHost"), !serial);
    QVERIFY(!section.shows("positionReceiverUdpPort"));
    section.settings.connectionType()->setRawValue(RTKSettings::Tcp);
    QVERIFY(section.shows("positionReceiverTcpHost") && section.shows("positionReceiverTcpPort"));
    QVERIFY(!section.shows("positionReceiverSerialPort") && !section.shows("positionReceiverUdpPort"));
    // Off until chosen: a receiver is sent nothing by default.
    QVERIFY(section.shows("positionReceiverSendCorrections"));
    QVERIFY(!section.receiver.configuration().sendCorrections);
    QVERIFY(QMetaObject::invokeMethod(section.find("positionReceiverSendCorrections"), "click"));
    QVERIFY(section.receiver.configuration().sendCorrections);
    section.settings.connectionType()->setRawValue(RTKSettings::Udp);
    QVERIFY(section.shows("positionReceiverUdpPort"));
    QVERIFY(!section.shows("positionReceiverTcpHost") && !section.shows("positionReceiverSerialPort"));
    QVERIFY(!section.shows("positionReceiverSendCorrections"));
    // UDP only receives, which is all a receiver that is never configured needs.
    QVERIFY(section.find("positionReceiverConnectButton")->isEnabled());
}

void GPSPositionReceiverTest::_bluetoothDeviceChoice()
{
    ScriptedBluetooth bluetooth;
    GPSReceiverBluetooth side(nullptr, bluetooth.platform());
    Section section(&side);
    section.settings.enabled()->setRawValue(true);
    section.settings.bluetoothAddress()->setRawValue(QString());
    section.settings.connectionType()->setRawValue(RTKSettings::Tcp);
    QVERIFY2(section.create(), qPrintable(section.engine.lastError()));
    auto* const picker = section.find("positionReceiverBluetoothDevice");
    auto* const scan = section.find("positionReceiverBluetoothScan");
    auto* const error = section.find("positionReceiverBluetoothScanError");
    auto* const connect = section.find("positionReceiverConnectButton");
    auto* const forget = section.find("positionReceiverBluetoothForget");
    QVERIFY(picker && scan && error && connect && forget);
    QVERIFY(!picker->isVisible());
    QVERIFY(!bluetooth.discovery);
    section.settings.connectionType()->setRawValue(RTKSettings::Bluetooth);
    QVERIFY(picker->isVisible() && scan->isVisible());
    QVERIFY(!section.shows("positionReceiverTcpHost") && !section.shows("positionReceiverSerialPort"));
    QVERIFY(bluetooth.discovery);
    QCOMPARE(bluetooth.discovery->scans, 0);
    QVERIFY(!connect->isEnabled());

    QVERIFY(QMetaObject::invokeMethod(scan, "click"));
    bluetooth.discovery->fail(QStringLiteral("Radio off"));
    QVERIFY(error->isVisible());
    QCOMPARE(error->property("text").toString(), QStringLiteral("Radio off"));
    QVERIFY(QMetaObject::invokeMethod(scan, "click"));
    QVERIFY(!error->isVisible());
    const QString address = QStringLiteral("00:11:22:33:44:05");
    const QString name = QStringLiteral("Handheld");
    bluetooth.discovery->find(name, address);
    bluetooth.discovery->find(name, QStringLiteral("00:11:22:33:44:04"));
    QCOMPARE(picker->property("count").toInt(), 3);
    QVERIFY(QMetaObject::invokeMethod(picker, "activated", Q_ARG(int, 2)));
    QCOMPARE(section.settings.bluetoothAddress()->rawValue().toString(), address);
    QCOMPARE(section.settings.bluetoothName()->rawValue().toString(), name);
    QVERIFY(!bluetooth.discovery->scanning());
    QVERIFY(connect->isEnabled());

    // A new scan clears the list of nearby devices. The saved device remains selectable.
    QVERIFY(QMetaObject::invokeMethod(scan, "click"));
    QCOMPARE(picker->property("count").toInt(), 1);
    QVERIFY(picker->property("currentText").toString().contains(address));
    QVERIFY(QMetaObject::invokeMethod(connect, "click"));
    QCOMPARE(section.receiver.activeEndpoint(), QStringLiteral("Handheld (00:11:22:33:44:05)"));
    QCOMPARE(section.scripted.workers.current()->type(), GPSType::passive);
    QVERIFY(!scan->isEnabled());
    QVERIFY(!bluetooth.discovery->scanning());
    section.receiver.disconnectReceiver();
    QVERIFY(forget->isVisible());
    QVERIFY(QMetaObject::invokeMethod(forget, "click"));
    QVERIFY(section.receiver.configuration().bluetoothAddress.isEmpty());
    QVERIFY(section.receiver.configuration().bluetoothName.isEmpty());
    QVERIFY(!connect->isEnabled());
}

void GPSPositionReceiverTest::_bluetoothDiscoveryEntries_data()
{
    QTest::addColumn<QString>("address");
    QTest::addColumn<bool>("selectable");
    QTest::newRow("empty") << QString() << false;
    QTest::newRow("null") << QStringLiteral("00:00:00:00:00:00") << false;
    QTest::newRow("malformed") << QStringLiteral("00:11:22:AA:BB:XX") << false;
    QTest::newRow("literal-percent") << QStringLiteral("00:11:22:AA:BB:CC") << true;
}

void GPSPositionReceiverTest::_bluetoothDiscoveryEntries()
{
    QFETCH(QString, address);
    QFETCH(bool, selectable);
    ScriptedBluetooth bluetooth;
    GPSReceiverBluetooth side(nullptr, bluetooth.platform());
    Section section(&side);
    section.settings.enabled()->setRawValue(true);
    section.settings.bluetoothAddress()->setRawValue(QString());
    section.settings.connectionType()->setRawValue(RTKSettings::Bluetooth);
    QVERIFY2(section.create(), qPrintable(section.engine.lastError()));
    auto* const picker = section.find("positionReceiverBluetoothDevice");
    QVERIFY(picker && bluetooth.discovery);
    const QString name = QStringLiteral("Survey %1 %2");
    bluetooth.discovery->find(name, address);
    QCOMPARE(picker->property("count").toInt(), selectable ? 2 : 1);
    QCOMPARE(picker->isEnabled(), selectable);
    if (selectable) {
        QVERIFY(QMetaObject::invokeMethod(picker, "activated", Q_ARG(int, 1)));
        const QString label = picker->property("currentText").toString();
        QVERIFY2(label.startsWith(name) && label.endsWith(address), qPrintable(label));
        QCOMPARE(section.receiver.configuration().bluetoothName, name);
        QCOMPARE(section.receiver.configuration().bluetoothAddress, address);
    }
}

void GPSPositionReceiverTest::_narrowBluetoothPicker()
{
    constexpr int width = 320;
    QmlWindowFixture window(width, 800);
    ScriptedBluetooth bluetooth;
    GPSReceiverBluetooth side(nullptr, bluetooth.platform());
    Section section(&side);
    const QString name = QStringLiteral("Survey receiver with a long manufacturer name and model number");
    const QString address = QStringLiteral("00:11:22:AA:BB:CC");
    const QString other = QStringLiteral("00:11:22:AA:BB:DD");
    section.settings.enabled()->setRawValue(true);
    section.settings.connectionType()->setRawValue(RTKSettings::Bluetooth);
    section.settings.bluetoothName()->setRawValue(name);
    section.settings.bluetoothAddress()->setRawValue(address);
    QVERIFY2(section.create(), qPrintable(section.engine.lastError()));
    auto* const root = qobject_cast<QQuickItem*>(section.item.get());
    QVERIFY(root);
    root->setWidth(width);
    QVERIFY(window.show(root));
    QVERIFY(bluetooth.discovery);
    bluetooth.discovery->find(name, other);
    auto* const picker = section.find("positionReceiverBluetoothDevice");
    QVERIFY(picker && picker->isEnabled());
    auto* const label = picker->property("contentItem").value<QQuickItem*>();
    QVERIFY(label);
    QTRY_VERIFY_WITH_TIMEOUT(label->width() > 0 && picker->width() <= width, TestTimeout::mediumMs());

    const auto verifyLabel = [](const QQuickItem* item, const QString& expectedAddress) {
        QVERIFY(item->implicitWidth() > item->width());
        QCOMPARE(item->property("elide").toInt(), int(Qt::ElideMiddle));
        const QFontMetricsF metrics(item->property("font").value<QFont>());
        const auto shown = metrics.elidedText(item->property("text").toString(), Qt::ElideMiddle, item->width());
        QVERIFY2(shown.startsWith(QStringLiteral("Survey")) && shown.endsWith(expectedAddress.right(5)), qPrintable(shown));
    };
    verifyLabel(label, address);
    auto* const popup = picker->property("popup").value<QObject*>();
    QVERIFY(popup && QMetaObject::invokeMethod(popup, "open"));
    QTRY_VERIFY_WITH_TIMEOUT(popup->property("opened").toBool(), TestTimeout::mediumMs());
    QVERIFY(window.waitForPolish());
    auto* const content = popup->property("contentItem").value<QQuickItem*>();
    QVERIFY(content);
    for (const auto& device : {address, other}) {
        const auto entries = findItems(content, [&device](QQuickItem* item) { return item->inherits("QQuickText") && item->property("text").toString().endsWith(device); });
        QCOMPARE(entries.size(), 1);
        verifyLabel(entries.first(), device);
    }
}

void GPSPositionReceiverTest::_bluetoothSelectionDuringScan_data()
{
    QTest::addColumn<bool>("removed");
    QTest::newRow("earlier-device") << false;
    QTest::newRow("no-longer-compatible") << true;
}

void GPSPositionReceiverTest::_bluetoothSelectionDuringScan()
{
    QFETCH(bool, removed);
    QmlWindowFixture window;
    ScriptedBluetooth bluetooth;
    GPSReceiverBluetooth side(nullptr, bluetooth.platform());
    Section section(&side);
    const QString saved = QStringLiteral("00:11:22:AA:BB:01");
    const QString target = QStringLiteral("00:11:22:AA:BB:03");
    const QString name = QStringLiteral("Survey receiver");
    section.settings.enabled()->setRawValue(true);
    section.settings.connectionType()->setRawValue(RTKSettings::Bluetooth);
    section.settings.bluetoothAddress()->setRawValue(saved);
    QVERIFY2(section.create(), qPrintable(section.engine.lastError()));
    auto* const root = qobject_cast<QQuickItem*>(section.item.get());
    QVERIFY(root && bluetooth.discovery);
    root->setWidth(window.window()->width());
    QVERIFY(window.show(root));
    auto* const picker = section.find("positionReceiverBluetoothDevice");
    QVERIFY(picker);
    auto* const popup = picker->property("popup").value<QObject*>();
    bluetooth.discovery->startScan();
    bluetooth.discovery->find(name, target);
    QVERIFY(window.waitForPolish());
    QVERIFY(popup && QMetaObject::invokeMethod(popup, "open"));
    QTRY_VERIFY_WITH_TIMEOUT(popup->property("opened").toBool(), TestTimeout::mediumMs());
    bluetooth.discovery->find(name, QStringLiteral("00:11:22:AA:BB:02"));
    if (removed) {
        bluetooth.discovery->remove(target);
    }
    QCOMPARE(picker->property("count").toInt(), 2);
    auto* const content = popup->property("contentItem").value<QQuickItem*>();
    QVERIFY(content && window.waitForPolish());
    const auto entries = findItems(content, [&](QQuickItem* item) { return item->inherits("QQuickText") && item->property("text").toString().endsWith(target); });
    QCOMPARE(entries.size(), 1);
    clickItem(entries.first());
    QTRY_VERIFY_WITH_TIMEOUT(!popup->property("visible").toBool(), TestTimeout::mediumMs());
    QCOMPARE(section.receiver.configuration().bluetoothAddress, removed ? saved : target);
    QCOMPARE(picker->property("currentIndex").toInt(), 0);
    QCOMPARE(picker->property("count").toInt(), 2);
    QCOMPARE(bluetooth.discovery->scanning(), removed);
}

void GPSPositionReceiverTest::_bluetoothScanResult()
{
    ScriptedBluetooth bluetooth;
    GPSReceiverBluetooth side(nullptr, bluetooth.platform());
    Section section(&side);
    const QString saved = QStringLiteral("00:11:22:AA:BB:01");
    section.settings.enabled()->setRawValue(true);
    section.settings.connectionType()->setRawValue(RTKSettings::Bluetooth);
    section.settings.bluetoothAddress()->setRawValue(saved);
    QVERIFY2(section.create(), qPrintable(section.engine.lastError()));
    auto* const scan = section.find("positionReceiverBluetoothScan");
    auto* const result = section.find("positionReceiverBluetoothScanResult");
    auto* const connect = section.find("positionReceiverConnectButton");
    QVERIFY(scan && result && connect && bluetooth.discovery);
    QVERIFY(!result->isVisible());
    QVERIFY(QMetaObject::invokeMethod(scan, "click"));
    bluetooth.discovery->finish();
    QVERIFY(result->isVisible());
    QCOMPARE(result->property("text").toString(), QStringLiteral("No Bluetooth Classic devices found."));
    QVERIFY(connect->isEnabled());
    QVERIFY(QMetaObject::invokeMethod(scan, "click"));
    QVERIFY(!result->isVisible());
    bluetooth.discovery->find(QStringLiteral("Saved"), saved.toLower());
    bluetooth.discovery->finish();
    QVERIFY(result->isVisible());
    QCOMPARE(result->property("text").toString(), QStringLiteral("Only the saved Bluetooth device was found."));
    QVERIFY(QMetaObject::invokeMethod(scan, "click"));
    QVERIFY(QMetaObject::invokeMethod(scan, "click"));
    QVERIFY(!result->isVisible());
    QVERIFY(QMetaObject::invokeMethod(scan, "click"));
    bluetooth.discovery->fail(QStringLiteral("Adapter error"));
    QVERIFY(!result->isVisible());
    QVERIFY(section.shows("positionReceiverBluetoothScanError"));
    QVERIFY(QMetaObject::invokeMethod(scan, "click"));
    bluetooth.discovery->find(QStringLiteral("Other"), QStringLiteral("00:11:22:AA:BB:02"));
    bluetooth.discovery->finish();
    QVERIFY(!result->isVisible());
    QCOMPARE(section.receiver.configuration().bluetoothAddress, saved);
}

void GPSPositionReceiverTest::_sharedBluetoothDiscovery()
{
    ScriptedBluetooth bluetooth;
    GPSReceiverBluetooth side(nullptr, bluetooth.platform());
    Section section(&side);
    section.settings.enabled()->setRawValue(true);
    section.settings.connectionType()->setRawValue(RTKSettings::Bluetooth);
    QVERIFY2(section.create(), qPrintable(section.engine.lastError()));

    RTKSettings settings;
    settings.receiverRole()->setRawValue(RTKSettings::ConfiguredBase);
    settings.connectionType()->setRawValue(RTKSettings::Bluetooth);
    ScriptedGPSReceiver base(nullptr, {.bluetooth = &side});
    GPSSettingsBindings::bindReceiver(&settings, &base.receiver);
    auto panel = section.engine.create(GPSTest::sourceQmlUrl(QStringLiteral("GPS/Qml/Receiver/GPSReceiverSettings.qml")),
                                       {{QStringLiteral("receiver"), QVariant::fromValue(&base.receiver)}, {QStringLiteral("settings"), QVariant::fromValue(&settings)}});
    QVERIFY2(panel, qPrintable(section.engine.lastError()));
    auto* const mainScan = panel->findChild<QQuickItem*>(QStringLiteral("rtkBluetoothScan"));
    auto* const otherScan = section.find("positionReceiverBluetoothScan");
    QVERIFY(mainScan && mainScan->isVisible() && otherScan && otherScan->isVisible());
    QVERIFY(QMetaObject::invokeMethod(mainScan, "click"));
    QVERIFY(bluetooth.discovery && bluetooth.discovery->scanning());
    QCOMPARE(mainScan->property("text"), otherScan->property("text"));
    // Closing the other picker must leave this scan running.
    section.settings.enabled()->setRawValue(false);
    QVERIFY(bluetooth.discovery->scanning());
    section.settings.enabled()->setRawValue(true);
    QVERIFY(QMetaObject::invokeMethod(otherScan, "click"));
    QVERIFY(!bluetooth.discovery->scanning());
    QCOMPARE(bluetooth.discovery->scans, 1);
    QVERIFY(QMetaObject::invokeMethod(mainScan, "click"));
    settings.connectionType()->setRawValue(RTKSettings::Tcp);
    QVERIFY(!bluetooth.discovery->scanning());
    QVERIFY(QMetaObject::invokeMethod(otherScan, "click"));
    section.item.reset();
    QVERIFY(!bluetooth.discovery->scanning());
}

void GPSPositionReceiverTest::_forgetsSavedDevice()
{
    Section section;
    QVERIFY2(section.create(), qPrintable(section.engine.lastError()));
    auto* const forget = section.find("positionReceiverForgetDevice");
    QVERIFY(forget && !forget->isVisible());
    section.settings.serialDevice()->setRawValue(QStringLiteral("usb:1546:01a9:position"));
    QCOMPARE(forget->isVisible(), section.receiver.serialSupported());
    if (section.receiver.serialSupported()) {
        section.settings.enabled()->setRawValue(true);
        QVERIFY(forget->isVisible());
        section.settings.enabled()->setRawValue(false);
        QVERIFY(forget->isVisible());
        QVERIFY(QMetaObject::invokeMethod(forget, "click"));
        QVERIFY(section.receiver.configuration().serialDevice.isEmpty());
        QVERIFY(!forget->isVisible());
    }
}

void GPSPositionReceiverTest::_connectsAndDisconnectsFromSection()
{
    Section section;
    section.receiver.facts()->setLiveUpdates(true);
    section.useTcp();
    section.settings.enabled()->setRawValue(true);
    QVERIFY2(section.create(), qPrintable(section.engine.lastError()));
    auto* const toggle = section.find("positionReceiverEnabled");
    auto* const host = section.find("positionReceiverTcpHost");
    auto* const connect = section.find("positionReceiverConnectButton");
    auto* const status = section.find("rtkReceiverStatus");
    auto* const fix = section.find("rtkFixType");
    QVERIFY(toggle && host && connect && status && fix);
    QVERIFY(host->isEnabled());

    // Connect opens the saved connection, as a receiver that is sent nothing, and locks the form.
    QVERIFY(QMetaObject::invokeMethod(connect, "click"));
    ScriptedReceiverWorker* const worker = section.scripted.workers.current();
    QVERIFY(worker);
    QCOMPARE(worker->type(), GPSType::passive);
    QVERIFY(!host->isEnabled());
    QVERIFY(!section.shows("positionReceiverOutputNote"));

    // The status is the receiver's: what it is doing, and the fix it reports.
    worker->ready();
    QVERIFY(section.receiver.facts()->telemetryAvailable());
    QCOMPARE(status->property("text").toString(), section.receiver.statusText());
    QVERIFY(!section.receiver.statusText().isEmpty());
    QVERIFY(!fix->isVisible());
    worker->position(fixReport(GPSFixQuality::Fix3D));
    QVERIFY(fix->isVisible());

    // The same button disconnects, which pauses the automatic connection and unlocks the form.
    QVERIFY(QMetaObject::invokeMethod(connect, "click"));
    QVERIFY(!section.receiver.hasReceiver());
    QVERIFY(host->isEnabled());

    // Turning the switch off disconnects a connected receiver, and its status goes.
    QVERIFY(QMetaObject::invokeMethod(connect, "click"));
    QVERIFY(section.receiver.hasReceiver());
    QVERIFY(QMetaObject::invokeMethod(toggle, "click"));
    QVERIFY(!section.settings.enabled()->rawValue().toBool());
    QVERIFY(!section.receiver.hasReceiver());
    QVERIFY(!host->isVisible());
    QTRY_VERIFY_WITH_TIMEOUT(!section.find("positionReceiverStatus"), TestTimeout::shortMs());
}

void GPSPositionReceiverTest::_switchProtocolClearsDisplayedSolution()
{
    Section section;
    section.useTcp();
    section.settings.enabled()->setRawValue(true);
    QVERIFY2(section.create(), qPrintable(section.engine.lastError()));
    auto* const detected = section.find("rtkDetectedReceiver");
    QVERIFY(detected);
    QVERIFY(section.receiver.connectReceiver());
    auto* const worker = section.scripted.workers.current();
    QVERIFY(worker);
    worker->ready();
    worker->detected(GPSType::ublox);
    worker->satellites({.inView = 12, .used = 9});
    auto fix = fixReport(GPSFixQuality::Fix3D);
    fix.integrity.jamming.state = GPSIntegrityReport::JammingState::Critical;
    fix.integrity.outputOverflowUs = 100;
    worker->position(fix);
    QVERIFY(detected->property("labelText").toString().contains(QStringLiteral("UBX")));
    QVERIFY(!section.receiver.errorMessage().isEmpty());
    QVERIFY(section.shows("gpsReceiverError"));
    QTRY_VERIFY_WITH_TIMEOUT(section.shows("rtkFixType"), TestTimeout::mediumMs());
    worker->detected(GPSType::ublox);
    QVERIFY(section.shows("rtkSatellites") && section.shows("rtkJamming") && section.shows("rtkFixType"));

    // The driver's empty count precedes detection. The new label must not wait a tick for the old rows to disappear.
    worker->satellites({});
    worker->detected(GPSType::passive);
    QCOMPARE(detected->property("labelText").toString(), QStringLiteral("NMEA"));
    QVERIFY(!section.shows("rtkSatellites"));
    QVERIFY(!section.shows("rtkJamming") && !section.shows("rtkFixType"));
    QVERIFY(!section.receiver.facts()->receiverWarning());
    QVERIFY(section.receiver.errorMessage().isEmpty());
    worker->satellites({.used = 7});
    QVERIFY(section.receiver.facts()->numSatellitesUsed()->deferredValueChangeSignal());
    worker->detected(GPSType::ublox);
    worker->position(fix);
    QVERIFY(section.receiver.errorMessage().isEmpty());
    fix.integrity.outputOverflowUs = 200;
    worker->position(fix);
    QVERIFY(!section.receiver.errorMessage().isEmpty());
}

void GPSPositionReceiverTest::_setsUpPositionAfterConfirmation()
{
    Section section;
    section.receiver.facts()->setLiveUpdates(true);
    section.useTcp();
    section.settings.enabled()->setRawValue(true);
    QVERIFY2(section.create(), qPrintable(section.engine.lastError()));
    QVERIFY(section.receiver.connectReceiver());
    auto& workers = section.scripted.workers;
    workers.current()->ready();
    workers.current()->position(fixReport(GPSFixQuality::Fix3D));
    QVERIFY(!section.shows("gpsSetUpPosition"));
    // A receiver that was a base holds its position.
    workers.current()->position(fixReport(GPSFixQuality::Static));
    QVERIFY(section.shows("gpsSetUpPosition"));

    MessageDialog dialog;
    auto* const button = section.find("gpsSetUpPosition");
    QVERIFY(QMetaObject::invokeMethod(button, "click"));
    QVERIFY(dialog.cancel());
    QVERIFY(!workers.current()->stopped());
    QVERIFY(QMetaObject::invokeMethod(button, "click"));
    QVERIFY(dialog.accept());
    QVERIFY(!section.receiver.hasReceiver());
    workers.finishRetired();
    QTRY_COMPARE_WITH_TIMEOUT(workers.count(), 2, TestTimeout::shortMs());
    QVERIFY(workers.current()->capturedConfig().setUpPosition);
    QVERIFY(!section.shows("gpsSetUpPosition"));
}

void GPSPositionReceiverTest::_settingsDuringReconnect_data()
{
    QTest::addColumn<bool>("disable");
    QTest::newRow("disable-before-editing") << true;
    QTest::newRow("external-endpoint-change") << false;
}

void GPSPositionReceiverTest::_settingsDuringReconnect()
{
    QFETCH(bool, disable);
    Section section;
    section.useTcp();
    section.settings.enabled()->setRawValue(true);
    QVERIFY2(section.create(), qPrintable(section.engine.lastError()));
    auto* const toggle = section.find("positionReceiverEnabled");
    auto* const host = section.find("positionReceiverTcpHost");
    auto* const button = section.find("positionReceiverConnectButton");
    QVERIFY(toggle && host && button);

    section.receiver.tick();
    auto& workers = section.scripted.workers;
    QVERIFY(workers.current());
    workers.current()->ready();
    expectLogMessage("GPS.Receiver.GPSReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("session ended")));
    workers.current()->fail(GPSConnectionError::DeviceError);
    verifyExpectedLogMessage();
    QVERIFY(section.receiver.reconnecting());
    QVERIFY(!host->isEnabled());
    QVERIFY(button->isEnabled());
    QCOMPARE(button->property("text").toString(), QStringLiteral("Disconnect"));

    if (disable) {
        QVERIFY(QMetaObject::invokeMethod(toggle, "click"));
        QVERIFY(!section.receiver.reconnecting());
    }
    // A Fact can change externally even while the form is locked. Retire the old endpoint's retry.
    section.settings.tcpHost()->setRawValue(QStringLiteral("new.test"));
    QVERIFY(!section.receiver.reconnecting());
    QVERIFY(section.receiver.errorMessage().isEmpty());
    section.settings.tcpPort()->setRawValue(3102);
    section.receiver.tick();
    QCOMPARE(workers.count(), 1);
    if (disable) {
        QVERIFY(QMetaObject::invokeMethod(toggle, "click"));
        section.receiver.tick();
    } else {
        QVERIFY(host->isEnabled());
        QCOMPARE(button->property("text").toString(), QStringLiteral("Connect"));
        QVERIFY(QMetaObject::invokeMethod(button, "click"));
    }
    QCOMPARE(workers.count(), 2);
    QCOMPARE(section.receiver.activeEndpoint(), QStringLiteral("new.test:3102"));
    workers.finishRetired();
    workers.current()->ready();
    QVERIFY(section.receiver.facts()->telemetryAvailable());
    QVERIFY(!host->isEnabled());
}

void GPSPositionReceiverTest::_dropDownShowsStatusWhileInUse()
{
    Fact* const enabled = SettingsManager::instance()->positionReceiverSettings()->enabled();
    enabled->setRawValue(false);
    GPSTest::QmlWindowFixture window;
    GPSTest::QmlEngine engine;
    const std::unique_ptr<QObject> page = engine.create(
        GPSTest::sourceQmlUrl(QStringLiteral("Toolbar/GPSIndicatorPage.qml")),
        {{QStringLiteral("parent"), QVariant::fromValue(window.contentItem())},
         {QStringLiteral("activeVehicle"), QVariant::fromValue(static_cast<QObject*>(nullptr))},
         {QStringLiteral("availableWidth"), 640}});
    QVERIFY2(page, qPrintable(engine.lastError()));
    QVERIFY(window.show());
    const auto connectButtons = [&page]() { return GPSTest::visibleItems(qobject_cast<QQuickItem*>(page.get()), "positionReceiverConnectButton"); };

    // Out of use, the drop-down has the GNSS receiver's status and Connect alone.
    QVERIFY(!page->findChild<QQuickItem*>(QStringLiteral("positionReceiverStatus")));
    QVERIFY(connectButtons().isEmpty());

    // In use, the position receiver's status follows the GNSS receiver's, with a Connect of its own.
    enabled->setRawValue(true);
    auto* const status = page->findChild<QQuickItem*>(QStringLiteral("positionReceiverStatus"));
    QVERIFY(status && status->isVisible());
    QCOMPARE(status->property("receiver").value<GPSReceiver*>(), GPSManager::instance()->positionReceiver());
    QCOMPARE(status->property("heading").toString(), QStringLiteral("Position Receiver Status"));
    QCOMPARE(connectButtons().size(), 1);
    // It is laid out as the other groups of the status column are: as wide, and above the last of them.
    QVERIFY(window.waitForPolish());
    auto* const gcsPosition = page->findChild<QQuickItem*>(QStringLiteral("gpsIndicatorGcsPosition"));
    QVERIFY(gcsPosition && gcsPosition->width() > 0);
    auto* const sourceStatus = gcsPosition->findChild<QQuickItem*>(QStringLiteral("gcsPositionSourceStatus"));
    QVERIFY(sourceStatus);
    verifyLabelFits(gcsPosition, sourceStatus->property("labelText").toString(), gcsPosition->width());
    QCOMPARE(status->width(), gcsPosition->width());
    QVERIFY(status->height() > 0);
    const qreal bottom = status->mapToItem(gcsPosition->parentItem(), QPointF(0, status->height())).y();
    QVERIFY2(bottom <= gcsPosition->y(), qPrintable(QStringLiteral("%1 > %2").arg(bottom).arg(gcsPosition->y())));
}

UT_REGISTER_TEST(GPSPositionReceiverTest)
