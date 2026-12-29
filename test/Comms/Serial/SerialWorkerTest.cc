#include "SerialWorkerTest.h"

#include <sys/stat.h>

#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtTest/QSignalSpy>

#include "SerialLink.h"
#include "Transport/Support/PseudoTerminal.h"

namespace {

/// Whether @a descriptor is open on the device file at @a path.
bool isOpenOn(int descriptor, const QString& path)
{
    struct stat opened{};
    struct stat device{};
    return (::fstat(descriptor, &opened) == 0) && (::stat(QFile::encodeName(path).constData(), &device) == 0) && (opened.st_rdev == device.st_rdev);
}

}  // namespace

void SerialWorkerTest::_occupiedPort_data()
{
    QTest::addColumn<bool>("autoConnect");
    QTest::newRow("automatic-is-quiet") << true;
    QTest::newRow("manual-reports-error") << false;
}

void SerialWorkerTest::_occupiedPort()
{
    QFETCH(bool, autoConnect);
    const GPSTest::PseudoTerminal terminal;
    QVERIFY(terminal.isValid());
    const QString portName = terminal.slavePath();
    QSerialPort occupied(portName);
    QVERIFY(occupied.open(QIODevice::ReadWrite));

    SerialConfiguration config(QStringLiteral("Occupied port"));
    config.setPortName(portName);
    config.setAutoConnect(autoConnect);
    SerialWorker worker(config.connectionSettings());
    worker.setupPort();
    QSignalSpy errors(&worker, &SerialWorker::errorOccurred);
    QSignalSpy disconnected(&worker, &SerialWorker::disconnected);
    if (!autoConnect) {
        expectLogMessage("Comms.Serial.SerialLink", QtWarningMsg, QRegularExpression("Port error:"));
        expectLogMessage("Comms.Serial.SerialLink", QtWarningMsg, QRegularExpression("Opening port.*failed:"));
    }
    worker.connectToPort();
    QCOMPARE(worker.port()->error(), QSerialPort::PermissionError);
    QVERIFY(!worker.isConnected());
    QCOMPARE(disconnected.count(), 1);
    QCOMPARE(errors.count(), autoConnect ? 0 : 1);
    if (!autoConnect) {
        verifyExpectedLogMessage();
        verifyExpectedLogMessage();
    }
}

UT_REGISTER_TEST_LIGHTWEIGHT(SerialWorkerTest)

void SerialWorkerTest::_settingsSnapshotAndAvailability()
{
    const GPSTest::PseudoTerminal terminal;
    QVERIFY(terminal.isValid());
    const QString name = terminal.slavePath();
    SerialConfiguration config(QStringLiteral("Snapshot"));
    config.setPortName(name);
    config.setBaud(115200);
    SerialWorker worker(config.connectionSettings());
    config.setPortName(QStringLiteral("/test/changed-after-snapshot"));
    config.setBaud(9600);
    QSignalSpy connected(&worker, &SerialWorker::connected);
    QSignalSpy errors(&worker, &SerialWorker::errorOccurred);
    QSignalSpy disconnected(&worker, &SerialWorker::disconnected);
    worker.connectToPort();
    QCOMPARE(connected.size(), 1);
    QVERIFY(errors.isEmpty());
    QCOMPARE(worker.port()->baudRate(), 115200);
    worker.checkPortAvailability({name});
    QVERIFY(worker.isConnected());
    worker.checkPortAvailability({config.portName()});
    QVERIFY(!worker.isConnected());
    QVERIFY(!worker.port()->isOpen());
    QCOMPARE(disconnected.size(), 1);
    worker.checkPortAvailability({});
    worker.disconnectFromPort();
    QCOMPARE(disconnected.size(), 1);
}

void SerialWorkerTest::_configurationFailure_data()
{
    QTest::addColumn<bool>("forceDtrLow");
    QTest::newRow("invalid-baud") << false;
    QTest::newRow("required-dtr-unavailable") << true;
}

void SerialWorkerTest::_configurationFailure()
{
    QFETCH(bool, forceDtrLow);
    const GPSTest::PseudoTerminal terminal;
    QVERIFY(terminal.isValid());
    const QString name = terminal.slavePath();
    SerialConnectionSettings settings;
    settings.portName = name;
    settings.dtrForceLow = forceDtrLow;
    settings.baud = forceDtrLow ? 115200 : -1;
    SerialWorker worker(settings);
    QSignalSpy connected(&worker, &SerialWorker::connected);
    QSignalSpy errors(&worker, &SerialWorker::errorOccurred);
    QSignalSpy disconnected(&worker, &SerialWorker::disconnected);
    worker.connectToPort();
    QVERIFY(connected.isEmpty());
    QCOMPARE(errors.size(), 1);
    QCOMPARE(disconnected.size(), 1);
    QVERIFY(!worker.isConnected());
    QVERIFY(!worker.port()->isOpen());
    QVERIFY(errors.first().first().toString().contains(QStringLiteral("Could not configure port")));
    QSerialPort reopened(name);
    QVERIFY(reopened.open(QIODevice::ReadWrite));
}

void SerialWorkerTest::_reservationLifetime()
{
    SerialPortManager ports;
    const QString name = QStringLiteral("/test/worker-claim");
    {
        SerialConnectionSettings settings;
        settings.portName = name;
        auto claim = ports.reservePort(name);
        QVERIFY(claim);
        SerialWorker worker(settings, std::move(claim));
        QVERIFY(!claim);
        QVERIFY(ports.isPortReserved(name));
        QVERIFY(!ports.reservePort(name));
        // No setup or open: early destruction must also release the claim safely.
    }
    QVERIFY(ports.reservePort(name));
}

void SerialWorkerTest::_reportsUnsentBytes()
{
    GPSTest::PseudoTerminal terminal;
    QVERIFY(terminal.isValid());
    SerialConnectionSettings settings;
    settings.portName = terminal.slavePath();
    settings.baud = 115200;
    SerialWorker worker(settings);
    worker.connectToPort();
    QVERIFY(worker.isConnected());

    // More than the terminal holds, so most of it waits until the device takes it.
    const QByteArray data(256 * 1024, 'x');
    qsizetype remaining = data.size();
    const auto handoff = connect(
        &worker, &SerialWorker::dataSent, this,
        [&](const QByteArray& sent) {
            remaining -= sent.size();
            QCOMPARE(worker.bytesToWrite(), worker.port()->bytesToWrite() + remaining);
        },
        Qt::DirectConnection);
    worker.postData(data.first(1200));
    worker.postData(data.sliced(1200));
    QCOMPARE(worker.bytesToWrite(), data.size());
    qsizetype taken = 0;
    QTRY_VERIFY_WITH_TIMEOUT((taken += terminal.readAvailable().size()) == data.size(), TestTimeout::longMs());
    QTRY_COMPARE_WITH_TIMEOUT(worker.bytesToWrite(), 0, TestTimeout::mediumMs());
    QCOMPARE(remaining, 0);
    disconnect(handoff);

    worker.writeData(data);
    QCOMPARE(worker.bytesToWrite(), data.size());
    worker.disconnectFromPort();
    QCOMPARE(worker.bytesToWrite(), 0);
}

void SerialWorkerTest::_linkRetargetedWhileOpen()
{
#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
    const GPSTest::PseudoTerminal firstTerminal;
    const GPSTest::PseudoTerminal secondTerminal;
    QVERIFY(firstTerminal.isValid() && secondTerminal.isValid());
    const QString first = firstTerminal.slavePath();
    const QString second = secondTerminal.slavePath();
    const QString alias = tempFilePath(QStringLiteral("pixhawk"));
    QVERIFY(QFile::link(first, alias));

    const SerialPortManager::Port firstPort{first, QFileInfo(first).fileName(), QGCSerialPortInfo::BoardTypeUnknown, QString()};
    const SerialPortManager::Port secondPort{second, QFileInfo(second).fileName(), QGCSerialPortInfo::BoardTypeUnknown, QString()};
    const QList<SerialPortManager::Port> inventory{firstPort, secondPort};
    SerialPortManager ports(nullptr, [&inventory] { return inventory; });
    (void) ports.availablePorts();
    SerialConnectionSettings settings;
    settings.portName = alias;
    auto worker = std::make_unique<SerialWorker>(settings, ports.reservePort(alias, QStringLiteral("the alias")));
    worker->connectToPort();
    QVERIFY(worker->isConnected());

    // The device opened is the one the alias led to
    QVERIFY(isOpenOn(worker->port()->handle(), first));

    // Pointed at the other device, the alias leaves the reservation with the device that is open
    QVERIFY(QFile::remove(alias));
    QVERIFY(QFile::link(second, alias));
    QVERIFY(!ports.canReservePort(first));
    QVERIFY(ports.canReservePort(second));
    QVERIFY(ports.canReservePort(alias));
    QVERIFY(isOpenOn(worker->port()->handle(), first));

    // and the next scan closes it, both devices still being there
    worker->checkPortAvailability({first, second});
    QVERIFY(!worker->isConnected());
    worker.reset();
    QVERIFY(ports.canReservePort(first));
#else
    QSKIP("Links to ports are followed only on Linux");
#endif
}

void SerialWorkerTest::_missingPort_data()
{
    _occupiedPort_data();
}

void SerialWorkerTest::_missingPort()
{
    QFETCH(bool, autoConnect);
    SerialConnectionSettings settings;
    settings.portName = QStringLiteral("/test/qgc-nonexistent-serial-port");
    settings.autoConnect = autoConnect;
    SerialWorker worker(settings);
    QSignalSpy errors(&worker, &SerialWorker::errorOccurred);
    QSignalSpy disconnected(&worker, &SerialWorker::disconnected);
    if (!autoConnect) {
        expectLogMessage("Comms.Serial.SerialLink", QtWarningMsg, QRegularExpression("Port error:"));
        expectLogMessage("Comms.Serial.SerialLink", QtWarningMsg, QRegularExpression("Opening port.*failed:"));
    }
    worker.connectToPort();
    QVERIFY(!worker.isConnected());
    QCOMPARE(errors.size(), autoConnect ? 0 : 1);
    QCOMPARE(disconnected.size(), 1);
    if (!autoConnect) {
        verifyExpectedLogMessage();
        verifyExpectedLogMessage();
    }
}
