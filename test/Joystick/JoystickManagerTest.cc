#include "JoystickManagerTest.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QEventLoop>
#include <QtCore/QFile>
#include <QtCore/QPointer>
#include <QtCore/QProcess>
#include <QtCore/QRegularExpression>
#include <QtCore/QSettings>
#include <QtCore/QTemporaryDir>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QSslCertificate>
#include <QtNetwork/QSslConfiguration>
#include <QtNetwork/QSslKey>
#include <QtNetwork/QSslServer>
#include <QtNetwork/QSslSocket>
#include <QtTest/QSignalSpy>

#include "JoystickManager.h"
#include "JoystickSDL.h"
#include "LocalHttpTestServer.h"
#include "MockJoystick.h"
#include "NTRIP/Support/NTRIPTlsTestFixtures.h"
#include "SDLJoystick.h"

namespace {

/// HTTPS server with the self-signed loopback test certificate. It answers each request with 200 OK once the
/// request, body included, has arrived, and keeps the last request.
class LocalHttpsTestServer
{
public:
    bool listen()
    {
        QSslConfiguration configuration = QSslConfiguration::defaultConfiguration();
        configuration.setLocalCertificate(QSslCertificate(GPSTest::SERVER_CERT_PEM, QSsl::Pem));
        configuration.setPrivateKey(QSslKey(GPSTest::PRIVATE_KEY_PEM, QSsl::Rsa, QSsl::Pem));
        configuration.setPeerVerifyMode(QSslSocket::VerifyNone);
        _server.setSslConfiguration(configuration);
        (void) QObject::connect(&_server, &QSslServer::pendingConnectionAvailable, &_server, [this]() {
            while (QTcpSocket* const socket = _server.nextPendingConnection()) {
                (void) QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                (void) QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket]() { _read(socket); });
                _read(socket);
            }
        });
        return _server.listen(QHostAddress::LocalHost, 0);
    }

    QString url(const QString& path) const
    {
        return QStringLiteral("https://127.0.0.1:%1%2").arg(_server.serverPort()).arg(path);
    }

    QByteArray lastRequest() const { return _lastRequest; }

private:
    void _read(QTcpSocket* socket)
    {
        QByteArray& request = _pending[socket];
        request.append(socket->readAll());
        const qsizetype headerEnd = request.indexOf("\r\n\r\n");
        if (headerEnd < 0) {
            return;
        }
        static const QRegularExpression contentLength(QStringLiteral("(?i)content-length:\\s*(\\d+)"));
        const QRegularExpressionMatch match = contentLength.match(QString::fromLatin1(request.left(headerEnd)));
        const qsizetype bodySize = match.hasMatch() ? match.captured(1).toLongLong() : 0;
        if ((request.size() - headerEnd - 4) < bodySize) {
            return;
        }

        _lastRequest = _pending.take(socket);
        socket->write("HTTP/1.1 200 OK\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
        socket->disconnectFromHost();
    }

    QSslServer _server;
    QHash<QTcpSocket*, QByteArray> _pending;
    QByteArray _lastRequest;
};

}  // namespace

void JoystickManagerTest::initTestCase()
{
    UnitTest::initTestCase();
    QVERIFY(JoystickSDL::init());
}

void JoystickManagerTest::init()
{
    UnitTest::init();
}

void JoystickManagerTest::cleanup()
{
    _mockJoystick1.reset();
    _mockJoystick2.reset();
    UnitTest::cleanup();
}

void JoystickManagerTest::_refreshJoysticks(JoystickManager* manager)
{
    SDLJoystick::pumpEvents();
    SDLJoystick::updateJoysticks();
    SDLJoystick::updateGamepads();
    manager->_checkForAddedOrRemovedJoysticks();
    QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
}

bool JoystickManagerTest::_multiJoysticksSupported()
{
    // Probe once: create two virtual joysticks and see whether the SDL backend
    // exposes both. If not (common under headless SDL / Wayland / privileged
    // hidraw), cache the negative result so each multi-joystick test can SKIP
    // immediately instead of wasting a full 1s timeout per test on _waitFor..().
    if (_multiJoystickSupport >= 0) {
        return _multiJoystickSupport == 1;
    }

    JoystickManager* manager = JoystickManager::instance();
    auto probe1 = std::unique_ptr<MockJoystick>(
        MockJoystick::create(QStringLiteral("__MultiProbe_A__"), 6, 16, 1));
    auto probe2 = std::unique_ptr<MockJoystick>(
        MockJoystick::create(QStringLiteral("__MultiProbe_B__"), 6, 16, 1));

    const bool valid = probe1 && probe1->isValid() && probe2 && probe2->isValid();
    // Reuse existing helper but with a tight ceiling — the backend either
    // surfaces both within a few hundred ms or never will.
    const bool exposedBoth = valid && _waitForJoystickNames(
        manager,
        {QStringLiteral("__MultiProbe_A__"), QStringLiteral("__MultiProbe_B__")},
        /*timeoutMs*/ 300);

    probe1.reset();
    probe2.reset();
    _refreshJoysticks(manager);

    _multiJoystickSupport = exposedBoth ? 1 : 0;
    return exposedBoth;
}

bool JoystickManagerTest::_waitForJoystickNames(JoystickManager* manager, const QStringList& expectedNames, int timeoutMs)
{
    return UnitTest::waitForCondition(
        [&]() {
            _refreshJoysticks(manager);

            const QStringList names = manager->availableJoystickNames();
            for (const QString& expectedName : expectedNames) {
                if (!names.contains(expectedName)) {
                    return false;
                }
            }
            return true;
        },
        timeoutMs, QStringLiteral("Expected joystick names discovered"));
}

//-----------------------------------------------------------------------------
// Discovery Tests
//-----------------------------------------------------------------------------
void JoystickManagerTest::_availableJoystickNamesTest()
{
    JoystickManager* manager = JoystickManager::instance();
    // Get initial count (may have physical joysticks connected)
    const auto initialCount = manager->availableJoystickNames().size();
    // Create a virtual joystick
    _mockJoystick1 =
        std::unique_ptr<MockJoystick>(MockJoystick::create(QStringLiteral("Manager Test Controller 1"), 6, 16, 1));
    QVERIFY(_mockJoystick1->isValid());
    QVERIFY(_waitForJoystickNames(manager, {QStringLiteral("Manager Test Controller 1")}));

    QStringList names = manager->availableJoystickNames();
    QVERIFY(names.size() >= initialCount + 1);
    QVERIFY(names.contains(QStringLiteral("Manager Test Controller 1")));
}

void JoystickManagerTest::_activeJoystickTest()
{
    JoystickManager* manager = JoystickManager::instance();
    // Create a virtual joystick
    _mockJoystick1 =
        std::unique_ptr<MockJoystick>(MockJoystick::create(QStringLiteral("Active Test Controller"), 6, 16, 1));
    QVERIFY(_mockJoystick1->isValid());
    QVERIFY(_waitForJoystickNames(manager, {QStringLiteral("Active Test Controller")}));

    // If no other joystick was active, this should become active
    Joystick* active = manager->activeJoystick();
    if (active != nullptr) {
        QVERIFY(!active->name().isEmpty());
    }
}

//-----------------------------------------------------------------------------
// Hot-plug Tests
//-----------------------------------------------------------------------------
void JoystickManagerTest::_joystickAddedSignalTest()
{
    JoystickManager* manager = JoystickManager::instance();
    QSignalSpy spy(manager, &JoystickManager::availableJoystickNamesChanged);
    QVERIFY(spy.isValid());
    // Create a virtual joystick
    _mockJoystick1 =
        std::unique_ptr<MockJoystick>(MockJoystick::create(QStringLiteral("Signal Test Controller"), 6, 16, 1));
    QVERIFY(_mockJoystick1->isValid());
    QVERIFY(_waitForJoystickNames(manager, {QStringLiteral("Signal Test Controller")}));

    // Signal should have been emitted
    QVERIFY(spy.size() >= 1);
}

void JoystickManagerTest::_joystickRemovedSignalTest()
{
    JoystickManager* manager = JoystickManager::instance();
    // Create and add a joystick first
    _mockJoystick1 =
        std::unique_ptr<MockJoystick>(MockJoystick::create(QStringLiteral("Remove Test Controller"), 6, 16, 1));
    QVERIFY(_mockJoystick1->isValid());
    QVERIFY(_waitForJoystickNames(manager, {QStringLiteral("Remove Test Controller")}));

    // Verify it's in the list
    QVERIFY(manager->availableJoystickNames().contains(QStringLiteral("Remove Test Controller")));
    QSignalSpy spy(manager, &JoystickManager::availableJoystickNamesChanged);
    QVERIFY(spy.isValid());
    // Remove the joystick
    _mockJoystick1.reset();
    _refreshJoysticks(manager);

    // Signal should have been emitted
    QVERIFY(spy.size() >= 1);
    // Verify it's no longer in the list
    QVERIFY(!manager->availableJoystickNames().contains(QStringLiteral("Remove Test Controller")));
}

void JoystickManagerTest::_instanceIdReuseNameMismatchManagerTest()
{
    JoystickManager *manager = JoystickManager::instance();
    const QString oldName = QStringLiteral("Manager Old Controller");
    const QString newName = QStringLiteral("Manager Replacement Controller");

    _mockJoystick1 = std::unique_ptr<MockJoystick>(MockJoystick::create(oldName, 6, 16, 1));
    QVERIFY(_mockJoystick1->isValid());
    QVERIFY(_waitForJoystickNames(manager, {oldName}));

    manager->_setActiveJoystickByName(oldName);
    auto *oldJoystick = qobject_cast<JoystickSDL *>(manager->joystickByName(oldName));
    QVERIFY(oldJoystick != nullptr);
    QPointer<QObject> staleGuard(oldJoystick);

    _mockJoystick1.reset();
    SDLJoystick::pumpEvents();
    SDLJoystick::updateJoysticks();
    SDLJoystick::updateGamepads();
    manager->_checkForAddedOrRemovedJoysticks();

    auto replacement = std::unique_ptr<MockJoystick>(MockJoystick::create(newName, 6, 16, 1));
    QVERIFY(replacement->isValid());

    // Force an instance-id collision to validate stale object replacement path.
    oldJoystick->setInstanceId(replacement->instanceId());

    _mockJoystick1 = std::move(replacement);
    QVERIFY(_waitForJoystickNames(manager, {newName}));

    auto *newJoystick = qobject_cast<JoystickSDL *>(manager->joystickByName(newName));
    QVERIFY(newJoystick != nullptr);
    QVERIFY(newJoystick != oldJoystick);
    QVERIFY(!manager->availableJoystickNames().contains(oldName));

    const Joystick *active = manager->activeJoystick();
    if (active) {
        QVERIFY(active != oldJoystick);
    }

    QVERIFY(UnitTest::waitForDeleted(staleGuard, TestTimeout::shortMs(),
                                     QStringLiteral("stale manager joystick after id/name mismatch")));
}

void JoystickManagerTest::_rawJoystickModeToggleRecreatesJoystickTest_data()
{
    QTest::addColumn<bool>("rescanQueuedFirst");

    QTest::newRow("mode change only") << false;
    // A hotplug rescan already in the event queue recreates the joystick before the manager's
    // deferred mode-change handling runs
    QTest::newRow("rescan queued before mode change") << true;
}

// Changing the per-device rawJoystick setting must recreate the joystick with the new axis
// layout and invalidate the stored calibration (#11017)
void JoystickManagerTest::_rawJoystickModeToggleRecreatesJoystickTest()
{
    QFETCH(bool, rescanQueuedFirst);

    JoystickManager* manager = JoystickManager::instance();
    const QString name = QStringLiteral("Raw Toggle Gamepad");

    // Gamepad axis mask so SDL synthesizes a gamepad mapping for the device
    const int instanceId = SDLJoystick::createVirtualJoystick(name, 6, 8, 0, 0, 0, SDLJoystick::kSixAxisGamepadMask);
    QVERIFY(instanceId >= 0);
    QVERIFY(_waitForJoystickNames(manager, {name}));

    auto* gamepadJoystick = qobject_cast<JoystickSDL*>(manager->joystickByName(name));
    QVERIFY(gamepadJoystick != nullptr);
    QVERIFY(gamepadJoystick->isGamepad());
    QPointer<QObject> staleGuard(gamepadJoystick);

    gamepadJoystick->settings()->calibrated()->setRawValue(true);

    // Stored button assignments must not survive the mode change: button numbering differs
    // between standardized gamepad buttons and raw indices
    {
        QSettings settings;
        settings.beginGroup(QStringLiteral("JoystickSettingsV2/%1/JoystickButtonActionSettingsArray/0").arg(name));
        settings.setValue(QStringLiteral("actionName"), QStringLiteral("Arm"));
    }

    // Match the real flow: the joystick setup page keeps configuration polling running
    // while the user toggles the setting, so the polling thread is up (crash regression)
    manager->_setActiveJoystickByName(name);
    gamepadJoystick->startConfiguration();

    // The manager reacts to the setting change by recreating the joystick through the raw path.
    // Rediscovery is queued to unwind the UI stack, so wait for the recreated object to appear.
    if (rescanQueuedFirst) {
        QVERIFY(QMetaObject::invokeMethod(manager, "_checkForAddedOrRemovedJoysticks", Qt::QueuedConnection));
    }
    gamepadJoystick->setRawJoystickMode(true);
    QTRY_VERIFY_WITH_TIMEOUT(qobject_cast<JoystickSDL*>(manager->joystickByName(name)) != gamepadJoystick,
                             TestTimeout::shortMs());

    auto* rawJoystick = qobject_cast<JoystickSDL*>(manager->joystickByName(name));
    QVERIFY(rawJoystick != nullptr);
    QVERIFY(rawJoystick != gamepadJoystick);
    QVERIFY(rawJoystick->rawJoystickMode());
    QVERIFY(!rawJoystick->isGamepad());
    QVERIFY(!rawJoystick->settings()->calibrated()->rawValue().toBool());
    QCOMPARE(rawJoystick->getButtonAction(0), rawJoystick->buttonActionNone());

    {
        QSettings settings;
        settings.beginGroup(QStringLiteral("JoystickSettingsV2/%1").arg(name));
        QVERIFY(!settings.childGroups().contains(QStringLiteral("JoystickButtonActionSettingsArray")));
    }

    QVERIFY(UnitTest::waitForDeleted(staleGuard, TestTimeout::shortMs(),
                                     QStringLiteral("stale joystick after raw mode toggle")));

    SDLJoystick::destroyVirtualJoystick(instanceId);
    _refreshJoysticks(manager);
}

// Unchecking raw mode on a device that defaults to it through the built-in RC transmitter list
// must persist an explicit override and recreate the joystick through the gamepad path (#11017).
// A plain fact write can't express this: false equals the fact default, so nothing would be
// stored or signalled; the setRawJoystickMode force-write is what makes this work.
void JoystickManagerTest::_rawJoystickModeUncheckListedDeviceTest()
{
    JoystickManager* manager = JoystickManager::instance();
    // The reserved VID:PID shares a synthesized-mapping name across the whole process (see
    // kVirtualRCRadioName in MockJoystick.h)
    const QString name = kVirtualRCRadioName;

    const int instanceId =
        SDLJoystick::createVirtualJoystick(name, 6, 8, 0, 0x0F0F, 0x0F0F, SDLJoystick::kSixAxisGamepadMask);
    QVERIFY(instanceId >= 0);
    QVERIFY(_waitForJoystickNames(manager, {name}));

    auto* rawJoystick = qobject_cast<JoystickSDL*>(manager->joystickByName(name));
    QVERIFY(rawJoystick != nullptr);
    QVERIFY(rawJoystick->gamepadMappingAvailable());
    QVERIFY(rawJoystick->rawJoystickMode());

    rawJoystick->setRawJoystickMode(false);
    QTRY_VERIFY_WITH_TIMEOUT(qobject_cast<JoystickSDL*>(manager->joystickByName(name)) != rawJoystick,
                             TestTimeout::shortMs());

    auto* gamepadJoystick = qobject_cast<JoystickSDL*>(manager->joystickByName(name));
    QVERIFY(gamepadJoystick != nullptr);
    QVERIFY(gamepadJoystick->isGamepad());
    QVERIFY(!gamepadJoystick->rawJoystickMode());

    SDLJoystick::destroyVirtualJoystick(instanceId);
    _refreshJoysticks(manager);
}

// Toggling raw mode away and back within one event-loop turn must coalesce into a no-op: the
// deferred handler re-checks the effective mode when it runs, so the joystick is neither
// stopped nor recreated and its stored button assignments survive (#11017 review)
void JoystickManagerTest::_rawJoystickModeFlapCoalescesTest()
{
    JoystickManager* manager = JoystickManager::instance();
    const QString name = kVirtualRCRadioName;

    const int instanceId =
        SDLJoystick::createVirtualJoystick(name, 6, 8, 0, 0x0F0F, 0x0F0F, SDLJoystick::kSixAxisGamepadMask);
    QVERIFY(instanceId >= 0);
    QVERIFY(_waitForJoystickNames(manager, {name}));

    auto* rawJoystick = qobject_cast<JoystickSDL*>(manager->joystickByName(name));
    QVERIFY(rawJoystick != nullptr);
    QVERIFY(rawJoystick->rawJoystickMode());
    QPointer<QObject> flapGuard(rawJoystick);

    {
        QSettings settings;
        settings.beginGroup(QStringLiteral("JoystickSettingsV2/%1/JoystickButtonActionSettingsArray/0").arg(name));
        settings.setValue(QStringLiteral("actionName"), QStringLiteral("Arm"));
    }

    // Change and restore before the deferred handler can run
    rawJoystick->setRawJoystickMode(false);
    rawJoystick->setRawJoystickMode(true);
    QCoreApplication::processEvents();
    QCoreApplication::processEvents();

    QVERIFY(!flapGuard.isNull());
    QCOMPARE(manager->joystickByName(name), rawJoystick);
    QVERIFY(rawJoystick->rawJoystickMode());

    {
        QSettings settings;
        settings.beginGroup(QStringLiteral("JoystickSettingsV2/%1").arg(name));
        QVERIFY(settings.childGroups().contains(QStringLiteral("JoystickButtonActionSettingsArray")));
    }

    SDLJoystick::destroyVirtualJoystick(instanceId);
    _refreshJoysticks(manager);
}

//-----------------------------------------------------------------------------
// Active Joystick Selection Tests
//-----------------------------------------------------------------------------
void JoystickManagerTest::_setActiveJoystickTest()
{
    // _multiJoysticksSupported() probes whether the SDL backend can expose two
    // joysticks simultaneously. On systems that can't, the probe times out and
    // emits a Test.UnitTest timeout warning — that warning is the expected probe
    // outcome, not a test failure.
    ignoreLogMessage("Test.UnitTest", QtWarningMsg,
                     QRegularExpression("Timeout waiting for condition"));
    if (!_multiJoysticksSupported()) {
        QSKIP("Skipping: backend did not expose two concurrent virtual joysticks");
    }
    JoystickManager* manager = JoystickManager::instance();
    // Create two virtual joysticks
    _mockJoystick1 =
        std::unique_ptr<MockJoystick>(MockJoystick::create(QStringLiteral("Select Test Controller 1"), 6, 16, 1));
    _mockJoystick2 =
        std::unique_ptr<MockJoystick>(MockJoystick::create(QStringLiteral("Select Test Controller 2"), 6, 16, 1));
    QVERIFY(_mockJoystick1->isValid());
    QVERIFY(_mockJoystick2->isValid());
    QVERIFY(_waitForJoystickNames(manager, {QStringLiteral("Select Test Controller 1"),
                                            QStringLiteral("Select Test Controller 2")}));

    QStringList names = manager->availableJoystickNames();
    QVERIFY(names.contains(QStringLiteral("Select Test Controller 1")));
    QVERIFY(names.contains(QStringLiteral("Select Test Controller 2")));
    QSignalSpy spy(manager, &JoystickManager::activeJoystickChanged);
    QVERIFY(spy.isValid());
    // Set active to the first controller
    manager->_setActiveJoystickByName(QStringLiteral("Select Test Controller 1"));
    Joystick* active = manager->activeJoystick();
    if (active != nullptr) {
        QCOMPARE(active->name(), QStringLiteral("Select Test Controller 1"));
    }
    // Switch to second controller
    manager->_setActiveJoystickByName(QStringLiteral("Select Test Controller 2"));
    active = manager->activeJoystick();
    if (active != nullptr) {
        QCOMPARE(active->name(), QStringLiteral("Select Test Controller 2"));
    }
}

void JoystickManagerTest::_autoSelectFirstJoystickTest()
{
    JoystickManager* manager = JoystickManager::instance();
    // Clear any active joystick by name
    manager->_setActiveJoystickByName(QString());
    QVERIFY(manager->activeJoystick() == nullptr);
    // Create a new joystick
    _mockJoystick1 =
        std::unique_ptr<MockJoystick>(MockJoystick::create(QStringLiteral("Auto Select Test Controller"), 6, 16, 1));
    QVERIFY(_mockJoystick1->isValid());
    QVERIFY(_waitForJoystickNames(manager, {QStringLiteral("Auto Select Test Controller")}));

    // Manager should auto-select the first available joystick
    // (behavior depends on settings, so just verify it doesn't crash)
    manager->availableJoystickNames();
}

//-----------------------------------------------------------------------------
// Polling Control Tests
//-----------------------------------------------------------------------------
void JoystickManagerTest::_pollingControlTest()
{
    JoystickManager* manager = JoystickManager::instance();
    // Create a virtual joystick
    _mockJoystick1 =
        std::unique_ptr<MockJoystick>(MockJoystick::create(QStringLiteral("Polling Test Controller"), 6, 16, 1));
    QVERIFY(_mockJoystick1->isValid());
    QVERIFY(_waitForJoystickNames(manager, {QStringLiteral("Polling Test Controller")}));

    // Event control through SDLJoystick namespace
    SDLJoystick::setJoystickEventsEnabled(true);
    QVERIFY(SDLJoystick::joystickEventsEnabled());
    SDLJoystick::setGamepadEventsEnabled(true);
    QVERIFY(SDLJoystick::gamepadEventsEnabled());
    // Pump and update events
    SDLJoystick::pumpEvents();
    SDLJoystick::updateJoysticks();
    SDLJoystick::updateGamepads();
    // Verify the manager has the joystick available
    QStringList names = manager->availableJoystickNames();
    QVERIFY(names.contains(QStringLiteral("Polling Test Controller")));
}

void JoystickManagerTest::_sensorUpdateRoutesToCorrectSignalsTest()
{
    JoystickManager *manager = JoystickManager::instance();
    _mockJoystick1 =
        std::unique_ptr<MockJoystick>(MockJoystick::create(QStringLiteral("Sensor Test Controller"), 6, 16, 1));
    QVERIFY(_mockJoystick1->isValid());

    QVERIFY(_waitForJoystickNames(manager, {QStringLiteral("Sensor Test Controller")}));


    Joystick *joystick = manager->joystickByName(QStringLiteral("Sensor Test Controller"));
    QVERIFY(joystick != nullptr);

    auto *sdlJoystick = qobject_cast<JoystickSDL *>(joystick);
    QVERIFY(sdlJoystick != nullptr);

    QSignalSpy accelSpy(joystick, &Joystick::accelerometerDataUpdated);
    QSignalSpy gyroSpy(joystick, &Joystick::gyroscopeDataUpdated);
    QVERIFY(accelSpy.isValid());
    QVERIFY(gyroSpy.isValid());

    manager->_handleSensorUpdate(sdlJoystick->instanceId(), 1, 1.0f, 2.0f, 3.0f);
    manager->_handleSensorUpdate(sdlJoystick->instanceId(), 2, 4.0f, 5.0f, 6.0f);

    QCOMPARE(accelSpy.count(), 1);
    QCOMPARE(gyroSpy.count(), 1);

    const QVector3D accelData = accelSpy.takeFirst().at(0).value<QVector3D>();
    const QVector3D gyroData = gyroSpy.takeFirst().at(0).value<QVector3D>();
    QCOMPARE(accelData, QVector3D(1.0f, 2.0f, 3.0f));
    QCOMPARE(gyroData, QVector3D(4.0f, 5.0f, 6.0f));
}

//-----------------------------------------------------------------------------
// Multiple Controller Management Tests
//-----------------------------------------------------------------------------
void JoystickManagerTest::_multipleControllerManagementTest()
{
    if (!_multiJoysticksSupported()) {
        QSKIP("Skipping: backend did not expose three concurrent virtual joysticks");
    }
    JoystickManager* manager = JoystickManager::instance();
    // Create three controllers
    _mockJoystick1 =
        std::unique_ptr<MockJoystick>(MockJoystick::create(QStringLiteral("Multi Controller 1"), 6, 16, 1));
    _mockJoystick2 =
        std::unique_ptr<MockJoystick>(MockJoystick::create(QStringLiteral("Multi Controller 2"), 4, 12, 1));
    auto mockJoystick3 =
        std::unique_ptr<MockJoystick>(MockJoystick::create(QStringLiteral("Multi Controller 3"), 8, 20, 2));
    QVERIFY(_mockJoystick1->isValid());
    QVERIFY(_mockJoystick2->isValid());
    QVERIFY(mockJoystick3->isValid());
    QVERIFY(_waitForJoystickNames(manager, {QStringLiteral("Multi Controller 1"),
                                            QStringLiteral("Multi Controller 2"),
                                            QStringLiteral("Multi Controller 3")}));

    QStringList names = manager->availableJoystickNames();
    QVERIFY(names.contains(QStringLiteral("Multi Controller 1")));
    QVERIFY(names.contains(QStringLiteral("Multi Controller 2")));
    QVERIFY(names.contains(QStringLiteral("Multi Controller 3")));
    // Set each as active in sequence
    manager->_setActiveJoystickByName(QStringLiteral("Multi Controller 1"));
    if (manager->activeJoystick() != nullptr) {
        QCOMPARE(manager->activeJoystick()->name(), QStringLiteral("Multi Controller 1"));
    }
    manager->_setActiveJoystickByName(QStringLiteral("Multi Controller 2"));
    if (manager->activeJoystick() != nullptr) {
        QCOMPARE(manager->activeJoystick()->name(), QStringLiteral("Multi Controller 2"));
    }
    manager->_setActiveJoystickByName(QStringLiteral("Multi Controller 3"));
    if (manager->activeJoystick() != nullptr) {
        QCOMPARE(manager->activeJoystick()->name(), QStringLiteral("Multi Controller 3"));
    }
    // Remove middle controller while another is active
    _mockJoystick2.reset();
    _refreshJoysticks(manager);

    names = manager->availableJoystickNames();
    QVERIFY(!names.contains(QStringLiteral("Multi Controller 2")));
    QVERIFY(names.contains(QStringLiteral("Multi Controller 1")));
    QVERIFY(names.contains(QStringLiteral("Multi Controller 3")));
    // Active joystick should still be valid - either our controller or another one
    // (if physical joysticks are connected, the manager may auto-select one of those)
    Joystick* active = manager->activeJoystick();
    if (active != nullptr) {
        // Verify we have some valid active joystick
        QVERIFY(!active->name().isEmpty());
        // If it's our controller 3, verify it specifically
        if (active->name() == QStringLiteral("Multi Controller 3")) {
            QCOMPARE(active->name(), QStringLiteral("Multi Controller 3"));
        }
    }
}

void JoystickManagerTest::_linkedGroupMembersTest()
{
    if (!_multiJoysticksSupported()) {
        QSKIP("Skipping: backend did not expose two concurrent virtual joysticks");
    }
    JoystickManager* manager = JoystickManager::instance();

    _mockJoystick1 =
        std::unique_ptr<MockJoystick>(MockJoystick::create(QStringLiteral("Group Test Controller 1"), 6, 16, 1));
    _mockJoystick2 =
        std::unique_ptr<MockJoystick>(MockJoystick::create(QStringLiteral("Group Test Controller 2"), 6, 16, 1));
    QVERIFY(_mockJoystick1->isValid());
    QVERIFY(_mockJoystick2->isValid());

    QVERIFY(_waitForJoystickNames(manager, {QStringLiteral("Group Test Controller 1"),
                                            QStringLiteral("Group Test Controller 2")}));

    Joystick* joystick1 = manager->joystickByName(QStringLiteral("Group Test Controller 1"));
    Joystick* joystick2 = manager->joystickByName(QStringLiteral("Group Test Controller 2"));
    QVERIFY(joystick1 != nullptr);
    QVERIFY(joystick2 != nullptr);

    joystick1->setLinkedGroupId(QStringLiteral("group-alpha"));
    joystick2->setLinkedGroupId(QStringLiteral("group-alpha"));

    const QStringList emptyGroupMembers = manager->linkedGroupMembers(QString());
    QVERIFY(emptyGroupMembers.isEmpty());

    const QStringList groupMembers = manager->linkedGroupMembers(QStringLiteral("group-alpha"));
    QVERIFY(groupMembers.contains(QStringLiteral("Group Test Controller 1")));
    QVERIFY(groupMembers.contains(QStringLiteral("Group Test Controller 2")));
    QCOMPARE(groupMembers.size(), 2);
}

void JoystickManagerTest::_joystickByNameTest()
{
    JoystickManager* manager = JoystickManager::instance();

    _mockJoystick1 =
        std::unique_ptr<MockJoystick>(MockJoystick::create(QStringLiteral("Lookup Test Controller"), 6, 16, 1));
    QVERIFY(_mockJoystick1->isValid());

    QVERIFY(_waitForJoystickNames(manager, {QStringLiteral("Lookup Test Controller")}));

    Joystick* found = manager->joystickByName(QStringLiteral("Lookup Test Controller"));
    QVERIFY(found != nullptr);
    QCOMPARE(found->name(), QStringLiteral("Lookup Test Controller"));

    Joystick* missing = manager->joystickByName(QStringLiteral("Missing Controller"));
    QVERIFY(missing == nullptr);
}

void JoystickManagerTest::_commandActionsTest()
{
    JoystickManager* manager = JoystickManager::instance();
    const auto command = [](const QString& name, const QString& commandLine) {
        return QVariantMap{{"name", name}, {"command", commandLine}};
    };

    // Entries without a name or with a repeated name are dropped, the rest are normalized and saved
    manager->setCommandActions({command("Flash", "echo flash"), command("", "echo nameless"),
                                command("Flash", "echo repeated"), command(" Lights ", " echo lights "),
                                QVariantMap{{"name", "Horn"},
                                            {"type", "rest"},
                                            {"method", "put"},
                                            {"url", "https://device/horn"},
                                            {"insecure", true}}});
    manager->_loadCommandActions();
    const QVariantList commandActions = manager->commandActions();
    QCOMPARE(commandActions.count(), 3);
    const QVariantMap lights = commandActions.at(1).toMap();
    QCOMPARE(lights.value("name").toString(), QStringLiteral("Lights"));
    QCOMPARE(lights.value("type").toString(), QStringLiteral("shell"));
    QCOMPARE(lights.value("command").toString(), QStringLiteral("echo lights"));
    const QVariantMap horn = commandActions.at(2).toMap();
    QCOMPARE(horn.value("type").toString(), QStringLiteral("rest"));
    QCOMPARE(horn.value("method").toString(), QStringLiteral("PUT"));
    QVERIFY(horn.value("insecure").toBool());

    // Joysticks offer every command as a button action
    _mockJoystick1 =
        std::unique_ptr<MockJoystick>(MockJoystick::create(QStringLiteral("Command Action Controller"), 6, 16, 1));
    QVERIFY(_mockJoystick1->isValid());
    QVERIFY(_waitForJoystickNames(manager, {QStringLiteral("Command Action Controller")}));
    Joystick* joystick = manager->joystickByName(QStringLiteral("Command Action Controller"));
    QVERIFY(joystick != nullptr);
    QVERIFY(joystick->assignableActionTitles().contains(JoystickManager::commandActionTitle(QStringLiteral("Lights"))));

    manager->setCommandActions({});
    QVERIFY(
        !joystick->assignableActionTitles().contains(JoystickManager::commandActionTitle(QStringLiteral("Lights"))));
}

void JoystickManagerTest::_runCommandActionTest()
{
    if (!JoystickManager::shellCommandsSupported()) {
        QSKIP("Command actions are not supported on this platform");
    }

    JoystickManager* manager = JoystickManager::instance();
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString outputPath = tempDir.filePath(QStringLiteral("command-ran"));
    manager->setCommandActions({
        QVariantMap{{"name", "Write"},
                    {"command", QStringLiteral("echo ran > \"%1\"").arg(QDir::toNativeSeparators(outputPath))}},
        QVariantMap{{"name", "Fail"}, {"command", "exit 3"}},
    });

    manager->runCommandAction(QStringLiteral("Write"));
    QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(outputPath), TestTimeout::mediumMs());

    // A failing command is logged and reported to the user
    expectLogMessage("Joystick.JoystickManager", QtWarningMsg, QRegularExpression(QStringLiteral("exit code: 3")));
    expectAppMessage(QRegularExpression(QStringLiteral("Fail.{0,2} failed \\(exit code 3\\)")));
    manager->runCommandAction(QStringLiteral("Fail"));
    QTRY_VERIFY_WITH_TIMEOUT(manager->findChildren<QProcess*>().isEmpty(), TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();

    manager->setCommandActions({});
}

void JoystickManagerTest::_runRestCommandActionTest()
{
    JoystickManager* manager = JoystickManager::instance();
    TestFixtures::LocalHttpTestServer server;
    QVERIFY(server.listen());
    server.installHttpResponder(QByteArray(), 200, "text/plain");

    const auto restCommand = [](const QString& name, const QString& url) {
        return QVariantMap{{"name", name},
                           {"type", "rest"},
                           {"method", "PUT"},
                           {"url", url},
                           {"headers", "X-Api-Key: secret\nnot a header"}};
    };
    manager->setCommandActions({restCommand("Flash", server.url("/flash?state=on")),
                                restCommand("Bad URL", QStringLiteral("ftp://device/flash"))});
    const auto waitForReplies = [manager]() {
        return QTest::qWaitFor([manager]() { return manager->findChildren<QNetworkReply*>().isEmpty(); },
                               TestTimeout::mediumMs());
    };

    // The request uses the method, URL and extra headers; malformed header lines are skipped
    expectLogMessage("Joystick.JoystickManager", QtWarningMsg, QRegularExpression(QStringLiteral("invalid header")));
    manager->runCommandAction(QStringLiteral("Flash"));
    verifyExpectedLogMessage();
    QTRY_VERIFY_WITH_TIMEOUT(server.lastRequest().startsWith("PUT /flash?state=on HTTP/1.1"), TestTimeout::mediumMs());
    QVERIFY(server.lastRequest().toLower().contains("x-api-key: secret"));
    QVERIFY(waitForReplies());

    // HTTP errors are logged and reported to the user
    server.installHttpResponder(QByteArray(), 404, "text/plain");
    expectLogMessage("Joystick.JoystickManager", QtWarningMsg, QRegularExpression(QStringLiteral("invalid header")));
    expectLogMessage("Joystick.JoystickManager", QtWarningMsg, QRegularExpression(QStringLiteral("HTTP status: 404")));
    expectAppMessage(QRegularExpression(QStringLiteral("Flash.{0,2} failed")));
    manager->runCommandAction(QStringLiteral("Flash"));
    QVERIFY(waitForReplies());
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();

    // Only http and https URLs are requested
    expectLogMessage("Joystick.JoystickManager", QtWarningMsg, QRegularExpression(QStringLiteral("invalid URL")));
    expectAppMessage(QRegularExpression(QStringLiteral("invalid http or https URL")));
    manager->runCommandAction(QStringLiteral("Bad URL"));
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();

    manager->setCommandActions({});
}

void JoystickManagerTest::_runCommandActionErrorsTest()
{
    JoystickManager* manager = JoystickManager::instance();
    manager->setCommandActions({
        QVariantMap{{"name", "Not set up"}, {"type", "shell"}, {"command", ""}},
        QVariantMap{{"name", "Killed"}, {"type", "shell"}, {"command", "kill -KILL $$"}},
    });

    // A button still assigned to a command that was removed or renamed
    expectLogMessage("Joystick.JoystickManager", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Unknown command action \"Horn\"")));
    manager->runCommandAction(QStringLiteral("Horn"));
    verifyExpectedLogMessage();

    // A command without a command line does nothing
    manager->runCommandAction(QStringLiteral("Not set up"));
    QVERIFY(manager->findChildren<QProcess*>().isEmpty());

    if (!JoystickManager::shellCommandsSupported()) {
        QSKIP("Shell commands are not supported on this platform");
    }
#ifdef Q_OS_WIN
    QSKIP("The killed command uses a POSIX shell");
#endif

    // A command that is killed is reported like one that fails
    expectLogMessage("Joystick.JoystickManager", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Command action \"Killed\" failed, exit code")));
    expectAppMessage(QRegularExpression(QStringLiteral("Killed.{0,2} failed \\(exit code")));
    manager->runCommandAction(QStringLiteral("Killed"));
    QTRY_VERIFY_WITH_TIMEOUT(manager->findChildren<QProcess*>().isEmpty(), TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();

    manager->setCommandActions({});
}

void JoystickManagerTest::_runRestCommandActionTlsTest()
{
    if (!QSslSocket::supportsSsl()) {
        QSKIP("TLS is not available");
    }

    JoystickManager* manager = JoystickManager::instance();
    LocalHttpsTestServer server;
    QVERIFY(server.listen());

    // A device on the local network with a self-signed certificate, switched with a JSON body
    const auto lightsCommand = [&server](const QString& name, bool insecure) {
        return QVariantMap{{"name", name},
                           {"type", "rest"},
                           {"method", "POST"},
                           {"url", server.url(QStringLiteral("/api/v1/lights"))},
                           {"headers", "Content-Type: application/json\nAuthorization: Bearer 3f9c2a7e"},
                           {"body", "{\"state\":\"on\",\"brightness\":80}"},
                           {"insecure", insecure}};
    };
    manager->setCommandActions(
        {lightsCommand(QStringLiteral("Lights"), true), lightsCommand(QStringLiteral("Lights checked"), false)});
    const auto waitForReplies = [manager]() {
        return QTest::qWaitFor([manager]() { return manager->findChildren<QNetworkReply*>().isEmpty(); },
                               TestTimeout::mediumMs());
    };

    // Without Insecure the self-signed certificate is rejected and reported
    expectLogMessage("Joystick.JoystickManager", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Command action \"Lights checked\" failed")));
    expectAppMessage(QRegularExpression(QStringLiteral("Lights checked.{0,2} failed")));
    manager->runCommandAction(QStringLiteral("Lights checked"));
    QVERIFY(waitForReplies());
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();
    QVERIFY(server.lastRequest().isEmpty());

    // Insecure accepts the certificate and sends the request with its headers and body
    manager->runCommandAction(QStringLiteral("Lights"));
    QTRY_VERIFY_WITH_TIMEOUT(server.lastRequest().startsWith("POST /api/v1/lights HTTP/1.1"), TestTimeout::mediumMs());
    const QByteArray request = server.lastRequest().toLower();
    QVERIFY(request.contains("content-type: application/json"));
    QVERIFY(request.contains("authorization: bearer 3f9c2a7e"));
    QVERIFY(server.lastRequest().endsWith("{\"state\":\"on\",\"brightness\":80}"));
    QVERIFY(waitForReplies());

    manager->setCommandActions({});
}

UT_REGISTER_TEST(JoystickManagerTest, TestLabel::Unit, TestLabel::Joystick)
