#include "GPSPositionReceiverTest.h"

#include <memory>

#include <QtCore/QRegularExpression>
#include <QtQuick/QQuickItem>

#include "Fact.h"
#include "GPSManager.h"
#include "GPSReceiver.h"
#include "GPSReceiverFactGroup.h"
#include "GPSSettingsBindings.h"
#include "PositionReceiverSettings.h"
#include "RTKSettings.h"
#include "Receiver/Support/GPSReceiverTestSupport.h"
#include "Receiver/Support/ScriptedReceiverWorker.h"
#include "SettingsManager.h"
#include "Support/GPSQmlTestHelpers.h"

using namespace GPSTest;

namespace {

/// The Position Receiver section over settings of its own and a scripted receiver that follows them, as the
/// application's position receiver follows the application's. The settings start as a new installation has them.
struct Section
{
    Section() { GPSSettingsBindings::bindPositionReceiver(&settings, &receiver); }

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
