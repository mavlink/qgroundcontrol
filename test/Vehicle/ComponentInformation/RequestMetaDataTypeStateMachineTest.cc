#include "RequestMetaDataTypeStateMachineTest.h"

#include <chrono>

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QLocale>
#include <QtCore/QRandomGenerator>
#include <QtCore/QRegularExpression>
#include <QtCore/QScopeGuard>
#include <QtCore/QStandardPaths>
#include <QtCore/QTemporaryDir>
#include <QtCore/QUuid>
#include <QtNetwork/QHostAddress>
#include <QtNetwork/QTcpServer>
#include <QtTest/QSignalSpy>

#include "CompInfoGeneral.h"
#include "CompInfoParam.h"
#include "ComponentInformationCache.h"
#include "ComponentInformationManager.h"
#include "FTPManager.h"
#include "FactMetaData.h"
#include "FileFixtures.h"
#include "LinkManager.h"
#include "LocalHttpTestServer.h"
#include "ManualScheduler.h"
#include "MockConfiguration.h"
#include "MockLink.h"
#include "MultiVehicleManager.h"
#include "ProcessFixtures.h"
#include "QGCLoggingCategoryManager.h"
#include "RequestMetaDataTypeStateMachine.h"
#include "UnitTest.h"
#include "Vehicle.h"
#include "VehicleLinkManager.h"

namespace {

constexpr auto timeouts = RequestMetaDataTypeStateMachine::defaultTimeouts;

QRegularExpression timeoutMessage(const QString& state, int timeoutMs)
{
    return QRegularExpression(QStringLiteral("^Timeout \".*%1\" after %2 ms").arg(state).arg(timeoutMs));
}

bool systemLocaleIsEnglish()
{
    return QLocale::system().name().startsWith(QLatin1String("en"));
}

}  // namespace

/// A vehicle that disconnects during the request is no metadata failure to warn of, which strict mode would report.
void RequestMetaDataTypeStateMachineTest::_disconnectDuringRequestIsNoFailure()
{
    Vehicle* const leaving = vehicle();
    auto* const general = leaving->compInfoManager()->compInfoGeneral(MAV_COMP_ID_AUTOPILOT1);
    QVERIFY(general);
    // As before the vehicle has answered, so that no cached file satisfies the request
    general->setUriMetaData(QString(), 0);

    RequestMetaDataTypeStateMachine requestMachine(leaving->compInfoManager(), this);
    QSignalSpy completeSpy(&requestMachine, &RequestMetaDataTypeStateMachine::requestComplete);
    _mockLink->disconnect();
    QVERIFY(leaving->vehicleLinkManager()->primaryLink().expired());
    requestMachine.request(general);
    QVERIFY(UnitTest::waitForSignalCount(completeSpy, 1, TestTimeout::mediumMs(), u"requestComplete"));
}

void RequestMetaDataTypeStateMachineTest::_typeToStringReflectsRequestedType()
{
    auto* manager = vehicle()->compInfoManager();
    QVERIFY(manager);

    RequestMetaDataTypeStateMachine requestMachine(manager, this);
    QSignalSpy completeSpy(&requestMachine, &RequestMetaDataTypeStateMachine::requestComplete);

    auto* general = manager->compInfoGeneral(MAV_COMP_ID_AUTOPILOT1);
    QVERIFY(general);
    requestMachine.request(general);
    QCOMPARE(requestMachine.typeToString(), QStringLiteral("COMP_METADATA_TYPE_GENERAL"));
    if (completeSpy.count() == 0) {
        QVERIFY(completeSpy.wait(TestTimeout::longMs()));
    }

    auto* param = manager->compInfoParam(MAV_COMP_ID_AUTOPILOT1);
    QVERIFY(param);
    requestMachine.request(param);
    QCOMPARE(requestMachine.typeToString(), QStringLiteral("COMP_METADATA_TYPE_PARAMETER"));
}

void RequestMetaDataTypeStateMachineTest::_requestCompleteEmittedForGeneral()
{
    auto* manager = vehicle()->compInfoManager();
    QVERIFY(manager);

    RequestMetaDataTypeStateMachine requestMachine(manager, this);
    QSignalSpy completeSpy(&requestMachine, &RequestMetaDataTypeStateMachine::requestComplete);

    auto* general = manager->compInfoGeneral(MAV_COMP_ID_AUTOPILOT1);
    QVERIFY(general);

    requestMachine.request(general);
    if (completeSpy.count() == 0) {
        QVERIFY(completeSpy.wait(TestTimeout::longMs()));
    }

    QCOMPARE(completeSpy.count(), 1);
    QVERIFY(!requestMachine.inProgress());
    QVERIFY2(general->available() || !general->uriMetaDataFallback().isEmpty(), "General metadata URI is empty after request");
}

void RequestMetaDataTypeStateMachineTest::_requestCompleteEmittedForParameter()
{
    auto* manager = vehicle()->compInfoManager();
    QVERIFY(manager);

    RequestMetaDataTypeStateMachine requestMachine(manager, this);
    QSignalSpy completeSpy(&requestMachine, &RequestMetaDataTypeStateMachine::requestComplete);

    auto* param = manager->compInfoParam(MAV_COMP_ID_AUTOPILOT1);
    QVERIFY(param);

    requestMachine.request(param);
    if (completeSpy.count() == 0) {
        QVERIFY(completeSpy.wait(TestTimeout::longMs()));
    }

    QCOMPARE(completeSpy.count(), 1);
    QVERIFY(!requestMachine.inProgress());
}

void RequestMetaDataTypeStateMachineTest::_sequentialRequestsReuseMachine()
{
    auto* manager = vehicle()->compInfoManager();
    QVERIFY(manager);

    RequestMetaDataTypeStateMachine requestMachine(manager, this);
    QSignalSpy completeSpy(&requestMachine, &RequestMetaDataTypeStateMachine::requestComplete);

    auto* general = manager->compInfoGeneral(MAV_COMP_ID_AUTOPILOT1);
    auto* param = manager->compInfoParam(MAV_COMP_ID_AUTOPILOT1);
    QVERIFY(general);
    QVERIFY(param);

    requestMachine.request(general);
    if (completeSpy.count() == 0) {
        QVERIFY(completeSpy.wait(TestTimeout::longMs()));
    }

    requestMachine.request(param);
    if (completeSpy.count() == 1) {
        QVERIFY(completeSpy.wait(TestTimeout::longMs()));
    }

    QCOMPARE(completeSpy.count(), 2);
    QVERIFY(!requestMachine.inProgress());
}

void RequestMetaDataTypeStateMachineTest::_missingMetadataDoesNotWarn_data()
{
    QTest::addColumn<MAV_AUTOPILOT>("autopilot");
    QTest::newRow("ArduPilot") << MAV_AUTOPILOT_ARDUPILOTMEGA;
    QTest::newRow("Betaflight") << MAV_AUTOPILOT_BETAFLIGHT;
}

void RequestMetaDataTypeStateMachineTest::_missingMetadataDoesNotWarn()
{
    QFETCH(MAV_AUTOPILOT, autopilot);
    if ((autopilot == MAV_AUTOPILOT_ARDUPILOTMEGA && !apmFirmwareSupported()) || (autopilot == MAV_AUTOPILOT_BETAFLIGHT && !betaflightFirmwareSupported())) {
        QSKIP("Firmware support not registered in this build");
    }

    _disconnectMockLink();
    _connectMockLink(autopilot);

    auto* manager = vehicle()->compInfoManager();
    QVERIFY(manager);

    RequestMetaDataTypeStateMachine requestMachine(manager, this);
    QSignalSpy completeSpy(&requestMachine, &RequestMetaDataTypeStateMachine::requestComplete);

    auto* general = manager->compInfoGeneral(MAV_COMP_ID_AUTOPILOT1);
    QVERIFY(general);

    requestMachine.request(general);
    if (completeSpy.count() == 0) {
        QVERIFY(completeSpy.wait(TestTimeout::longMs()));
    }

    QCOMPARE(completeSpy.count(), 1);
    QVERIFY(vehicle()->isInitialConnectComplete());
}

void RequestMetaDataTypeStateMachineTest::_requestSkipsCompInfoOnHighLatencyLink()
{
    // High-latency link skips metadata requests, resulting in the expected failure warning.
    ignoreLogMessage("ComponentInformation.RequestMetaDataTypeStateMachine", QtWarningMsg, QRegularExpression("failed to load metadata"));
    _disconnectMockLink();

    LinkManager::instance()->setConnectionsAllowed();
    auto* mvm = MultiVehicleManager::instance();
    QVERIFY(!mvm->activeVehicle());

    QSignalSpy activeVehicleSpy{mvm, &MultiVehicleManager::activeVehicleChanged};
    auto* mockConfig = new MockConfiguration(QStringLiteral("HighLatencyCompInfoMock"));
    mockConfig->setFirmwareType(MAV_AUTOPILOT_PX4);
    mockConfig->setVehicleType(MAV_TYPE_QUADROTOR);
    mockConfig->setHighLatency(true);
    mockConfig->setDynamic(true);

    SharedLinkConfigurationPtr linkConfig = LinkManager::instance()->addConfiguration(mockConfig);
    QVERIFY(LinkManager::instance()->createConnectedLink(linkConfig));

    _mockLink = qobject_cast<MockLink*>(linkConfig->link());
    QVERIFY(_mockLink);

    QVERIFY(activeVehicleSpy.wait(TestTimeout::longMs()));
    _vehicle = mvm->activeVehicle();
    QVERIFY(_vehicle);

    QSignalSpy initialConnectCompleteSpy{_vehicle, &Vehicle::initialConnectComplete};
    QVERIFY(_vehicle->isInitialConnectComplete() || initialConnectCompleteSpy.wait(TestTimeout::longMs()));

    auto* manager = vehicle()->compInfoManager();
    QVERIFY(manager);

    _mockLink->clearReceivedMavCommandCounts();

    RequestMetaDataTypeStateMachine requestMachine(manager, this);
    QSignalSpy completeSpy(&requestMachine, &RequestMetaDataTypeStateMachine::requestComplete);

    auto* general = manager->compInfoGeneral(MAV_COMP_ID_AUTOPILOT1);
    QVERIFY(general);

    requestMachine.request(general);
    if (completeSpy.count() == 0) {
        QVERIFY(completeSpy.wait(TestTimeout::longMs()));
    }

    QCOMPARE(completeSpy.count(), 1);
    QCOMPARE(_mockLink->receivedMavCommandCount(MAV_CMD_REQUEST_MESSAGE), 0);
    QVERIFY(!requestMachine.inProgress());

    _disconnectMockLink();
}

void RequestMetaDataTypeStateMachineTest::_requestUsesCachedMetadataForParameter()
{
    auto* manager = vehicle()->compInfoManager();
    QVERIFY(manager);
    QVERIFY_TRUE_WAIT(!manager->inProgress(), TestTimeout::mediumMs());

    auto* param = manager->compInfoParam(MAV_COMP_ID_AUTOPILOT1);
    QVERIFY(param);

    static constexpr uint32_t crc = 0x1234ABCD;
    param->setUriMetaData(QStringLiteral("http://example.invalid/cache-hit-param.json"), crc);

    const QString fileTag = QString::asprintf("%08x_%02i_%i", crc, static_cast<int>(param->type), 0);
    const QString tempJsonFile = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
                                     .filePath(QStringLiteral("qgc-compinfo-cache-hit-%1.json").arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));

    QFile file(tempJsonFile);
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    const QByteArray jsonMetadata = R"({"version":1,"parameters":[{"name":"CACHE_HIT_PARAM","type":"Float","shortDesc":"Loaded from cache"}]})";
    QCOMPARE(file.write(jsonMetadata), jsonMetadata.size());
    file.close();

    const QString cachedPath = manager->fileCache().insert(fileTag, tempJsonFile);
    QVERIFY(!cachedPath.isEmpty());
    QVERIFY(QFile::exists(cachedPath));

    _mockLink->clearReceivedMavCommandCounts();
    const int initialCompMetadataRequests = _mockLink->receivedRequestMessageCount(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_COMPONENT_METADATA);
    const int initialCompInformationRequests = _mockLink->receivedRequestMessageCount(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_COMPONENT_INFORMATION);

    RequestMetaDataTypeStateMachine requestMachine(manager, this);
    QSignalSpy completeSpy(&requestMachine, &RequestMetaDataTypeStateMachine::requestComplete);

    requestMachine.request(param);
    if (completeSpy.count() == 0) {
        QVERIFY(completeSpy.wait(TestTimeout::longMs()));
    }

    QCOMPARE(completeSpy.count(), 1);
    QCOMPARE(_mockLink->receivedRequestMessageCount(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_COMPONENT_METADATA), initialCompMetadataRequests);
    QCOMPARE(_mockLink->receivedRequestMessageCount(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_COMPONENT_INFORMATION), initialCompInformationRequests);
    QVERIFY(!requestMachine.inProgress());

    FactMetaData* metadata = param->factMetaDataForName(QStringLiteral("CACHE_HIT_PARAM"), FactMetaData::valueTypeFloat);
    QVERIFY(metadata);
    QCOMPARE(metadata->shortDescription(), QStringLiteral("Loaded from cache"));
}

// The metadata of every vehicle would otherwise pile up in the temporary directory. Nor may a download touch a file
// with the name that the metadata has on the vehicle: another vehicle can be downloading the same one.
void RequestMetaDataTypeStateMachineTest::_compressedMetadataLeavesNoTemporaryFiles()
{
    auto* manager = vehicle()->compInfoManager();
    QVERIFY(manager);
    QVERIFY_TRUE_WAIT(!manager->inProgress(), TestTimeout::mediumMs());
    auto* param = manager->compInfoParam(MAV_COMP_ID_AUTOPILOT1);
    QVERIFY(param);

    const TestFixtures::TempLocationFixture tempLocation(tempDirPath());
    QVERIFY(!tempLocation.path().isEmpty());
    const QString otherDownload = QDir(tempLocation.path()).filePath(QStringLiteral("parameter.json.xz"));
    QVERIFY(TestFixtures::writeFile(otherDownload, "Other vehicle"));

    const uint32_t crc = QRandomGenerator::global()->generate() | 1U;
    param->setUriMetaData(QStringLiteral("mftp://[;comp=1]parameter.json.xz"), crc);

    RequestMetaDataTypeStateMachine requestMachine(manager, this);
    QSignalSpy completeSpy(&requestMachine, &RequestMetaDataTypeStateMachine::requestComplete);
    requestMachine.request(param);
    QTRY_COMPARE_WITH_TIMEOUT(completeSpy.count(), 1, TestTimeout::longMs());

    const QString cachedPath = manager->fileCache().access(QString::asprintf("%08x_%02i_%i", crc, static_cast<int>(param->type), 0));
    QCOMPARE(TestFixtures::readFile(cachedPath), TestFixtures::readFile(QStringLiteral(":MockLink/Parameter.MetaData.json")));
    QCOMPARE(TestFixtures::readFile(otherDownload), QByteArray("Other vehicle"));
    QVERIFY(QFile::remove(otherDownload));
    QCOMPARE(QDir(tempLocation.path()).entryList(QDir::Files), QStringList());
    QCOMPARE(QDir(tempDirPath()).entryList(QDir::Files), QStringList());
}

// A metadata download that is clearly not going to finish in a sane time must be abandoned early: it sits in
// front of parameter load, and on a slow telemetry link the projection is obvious within a few seconds.
void RequestMetaDataTypeStateMachineTest::_slowFtpDownloadAbortsEarly()
{
    auto* manager = vehicle()->compInfoManager();
    QVERIFY(manager);
    QVERIFY_TRUE_WAIT(!manager->inProgress(), TestTimeout::mediumMs());

    auto* param = manager->compInfoParam(MAV_COMP_ID_AUTOPILOT1);
    QVERIFY(param);
    // Random CRC so the file cache cannot satisfy the request
    param->setUriMetaData(QStringLiteral("mftp://[;comp=1]parameter.json.xz"), QRandomGenerator::global()->generate());

    // Debug output for the category is off by default; enable it so the abort message is captured
    const char* category = "ComponentInformation.RequestMetaDataTypeStateMachine";
    QGCLoggingCategoryManager::instance()->setCategoryEnabled(category, true);
    const auto restoreLogging = qScopeGuard([category]() { QGCLoggingCategoryManager::instance()->setCategoryEnabled(category, false); });
    ignoreLogMessage(category, QtDebugMsg, QRegularExpression(".*"));
    ignoreLogMessage(category, QtWarningMsg, QRegularExpression("failed to load metadata"));
    expectLogMessage(category, QtDebugMsg, QRegularExpression("Slow download, aborting"));

    ManualScheduler clock;
    int reports = 0;
    RequestMetaDataTypeStateMachine requestMachine(manager, this, timeouts, &clock);
    QSignalSpy completeSpy(&requestMachine, &RequestMetaDataTypeStateMachine::requestComplete);

    // Set the time before the state sees each progress report. The first starts the measurement.
    connect(vehicle()->ftpManager(), &FTPManager::commandProgress, &requestMachine, [&]() {
        ++reports;
        if (reports == 2) {
            QVERIFY(clock.advanceBy(std::chrono::milliseconds(timeouts.slowDownloadCheck)));
        } else if (reports == 3) {
            QVERIFY(clock.advanceBy(std::chrono::milliseconds(1)));
        }
    });
    requestMachine.request(param);
    QVERIFY_SIGNAL_COUNT_WAIT(completeSpy, 1, TestTimeout::mediumMs());

    verifyExpectedLogMessage();
    QCOMPARE(reports, 3);
    QVERIFY(!requestMachine.inProgress());
}

void RequestMetaDataTypeStateMachineTest::_metadataUriFillsItsField_data()
{
    QTest::addColumn<bool>("deprecatedMessage");

    QTest::newRow("COMPONENT_METADATA") << false;
    QTest::newRow("COMPONENT_INFORMATION") << true;
}

void RequestMetaDataTypeStateMachineTest::_metadataUriFillsItsField()
{
    QFETCH(bool, deprecatedMessage);

    auto* manager = vehicle()->compInfoManager();
    QVERIFY(manager);
    QVERIFY_TRUE_WAIT(!manager->inProgress(), TestTimeout::mediumMs());

    // MockLink answers neither request, so the ack and the message below are the answer
    mockLink()->clearReceivedRequestMessageCounts();
    mockLink()->setRequestMessageNoResponse(MAVLINK_MSG_ID_COMPONENT_METADATA);
    mockLink()->setRequestMessageNoResponse(MAVLINK_MSG_ID_COMPONENT_INFORMATION);
    const auto requested = [this](int messageId) { return mockLink()->receivedRequestMessageCount(MAV_COMP_ID_AUTOPILOT1, messageId) > 0; };

    // A URI of 100 characters fills the field and so has no NUL. This one names nothing to download.
    char uri[MAVLINK_MSG_COMPONENT_METADATA_FIELD_URI_LEN];
    for (char& character : uri) {
        character = 'u';
    }
    ignoreLogMessage("ComponentInformation.RequestMetaDataTypeStateMachine", QtWarningMsg, QRegularExpression("unsupported or malformed URI"));
    ignoreLogMessage("ComponentInformation.RequestMetaDataTypeStateMachine", QtWarningMsg, QRegularExpression("failed to load metadata"));

    CompInfoGeneral general(MAV_COMP_ID_AUTOPILOT1, vehicle());
    RequestMetaDataTypeStateMachine requestMachine(manager, this);
    QSignalSpy completeSpy(&requestMachine, &RequestMetaDataTypeStateMachine::requestComplete);
    requestMachine.request(&general);
    QTRY_VERIFY_WITH_TIMEOUT(requested(MAVLINK_MSG_ID_COMPONENT_METADATA), TestTimeout::mediumMs());

    mavlink_message_t message{};
    if (deprecatedMessage) {
        // A vehicle without COMPONENT_METADATA is asked for the message it replaced. In that one
        // peripherals_metadata_uri follows general_metadata_uri.
        mockLink()->sendUnexpectedCommandAck(MAV_CMD_REQUEST_MESSAGE, MAV_RESULT_UNSUPPORTED);
        QTRY_VERIFY_WITH_TIMEOUT(requested(MAVLINK_MSG_ID_COMPONENT_INFORMATION), TestTimeout::mediumMs());
        static_assert(sizeof(uri) == MAVLINK_MSG_COMPONENT_INFORMATION_FIELD_GENERAL_METADATA_URI_LEN);
        const char peripheralsUri[MAVLINK_MSG_COMPONENT_INFORMATION_FIELD_PERIPHERALS_METADATA_URI_LEN] = "SHOULD_NOT_APPEAR";
        (void) mavlink_msg_component_information_pack_chan(
            mockLink()->vehicleId(), MAV_COMP_ID_AUTOPILOT1, mockLink()->outgoingMavlinkChannel(), &message, 0, 0, uri, 0, peripheralsUri);
    } else {
        (void) mavlink_msg_component_metadata_pack_chan(mockLink()->vehicleId(), MAV_COMP_ID_AUTOPILOT1, mockLink()->outgoingMavlinkChannel(), &message, 0, 0, uri);
    }
    mockLink()->respondWithMavlinkMessage(message);
    mockLink()->sendUnexpectedCommandAck(MAV_CMD_REQUEST_MESSAGE, MAV_RESULT_ACCEPTED);

    QTRY_COMPARE_WITH_TIMEOUT(general.uriMetaData(), QString(sizeof(uri), QLatin1Char('u')), TestTimeout::mediumMs());

    if (completeSpy.isEmpty()) {
        QVERIFY(completeSpy.wait(TestTimeout::longMs()));
    }
}

// A state that times out is left while its download is still running. The download has to end with the state:
// one that ran on completed whichever state was current when it ended, and kept the vehicle's FTP session.
void RequestMetaDataTypeStateMachineTest::_downloadEndsWithItsState()
{
    auto* manager = vehicle()->compInfoManager();
    QVERIFY(manager);
    QVERIFY_TRUE_WAIT(!manager->inProgress(), TestTimeout::mediumMs());

    auto* param = manager->compInfoParam(MAV_COMP_ID_AUTOPILOT1);
    QVERIFY(param);
    // Random CRC so the file cache cannot satisfy the request
    param->setUriMetaData(QStringLiteral("mftp://[;comp=1]parameter.json.xz"), QRandomGenerator::global()->generate());

    const char* category = "ComponentInformation.RequestMetaDataTypeStateMachine";
    expectLogMessage("Utilities.StateMachine.QGCStateMachine", QtWarningMsg, timeoutMessage(QStringLiteral("RequestMetaDataJson"), timeouts.metaDataDownload));
    expectLogMessage(category, QtWarningMsg, QRegularExpression("failed to load metadata"));

    ManualScheduler clock;
    QSignalSpy downloadCompleteSpy(vehicle()->ftpManager(), &FTPManager::downloadComplete);
    RequestMetaDataTypeStateMachine requestMachine(manager, this, timeouts, &clock);
    QSignalSpy completeSpy(&requestMachine, &RequestMetaDataTypeStateMachine::requestComplete);

    // Expire only the first download, once the FTP session is transferring data.
    connect(
        vehicle()->ftpManager(), &FTPManager::commandProgress, &requestMachine, [&]() { QVERIFY(clock.advanceBy(std::chrono::milliseconds(timeouts.metaDataDownload))); },
        Qt::SingleShotConnection);
    requestMachine.request(param);
    QVERIFY_SIGNAL_COUNT_WAIT(completeSpy, 1, TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();

    // The download was given up when its state was left, with an error
    QCOMPARE(downloadCompleteSpy.count(), 1);
    QVERIFY(!downloadCompleteSpy.first().at(1).toString().isEmpty());

    // So the vehicle's FTP session is free: the same file is downloaded now, where a request that found the
    // session taken failed with a warning
    requestMachine.request(param);
    QVERIFY_SIGNAL_COUNT_WAIT(completeSpy, 2, TestTimeout::longMs());
    QCOMPARE(downloadCompleteSpy.count(), 2);
    QVERIFY(downloadCompleteSpy.last().at(1).toString().isEmpty());
}

void RequestMetaDataTypeStateMachineTest::_httpDownloadEndsWithItsState_data()
{
    QTest::addColumn<bool>("translation");

    QTest::newRow("metadata") << false;
    QTest::newRow("translation") << true;
}

void RequestMetaDataTypeStateMachineTest::_httpDownloadEndsWithItsState()
{
    QFETCH(bool, translation);
    if (translation && systemLocaleIsEnglish()) {
        QSKIP("No translation is downloaded for an English locale");
    }

    auto* manager = vehicle()->compInfoManager();
    QVERIFY(manager);
    QVERIFY_TRUE_WAIT(!manager->inProgress(), TestTimeout::mediumMs());
    auto* param = manager->compInfoParam(MAV_COMP_ID_AUTOPILOT1);
    QVERIFY(param);

    // Accepts a connection and never answers it
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QSignalSpy connectionSpy(&server, &QTcpServer::newConnection);

    TestFixtures::LocalHttpTestServer metadataServer;
    TestFixtures::LocalHttpTestServer summaryServer;
    if (translation) {
        QVERIFY_NO_FAILURE(_setUpTranslatedParameterMetadata(metadataServer, summaryServer, QStringLiteral("http://127.0.0.1:%1/translation.ts").arg(server.serverPort())));
    } else {
        param->setUriMetaData(QStringLiteral("http://127.0.0.1:%1/parameter.json").arg(server.serverPort()), QRandomGenerator::global()->generate());
    }

    const int timeoutMs = translation ? timeouts.translation : timeouts.metaDataDownload;
    const auto timeout = timeoutMessage(translation ? QStringLiteral("RequestTranslate") : QStringLiteral("RequestMetaDataJson"), timeoutMs);
    ManualScheduler clock;
    RequestMetaDataTypeStateMachine requestMachine(manager, this, timeouts, &clock);
    QSignalSpy completeSpy(&requestMachine, &RequestMetaDataTypeStateMachine::requestComplete);

    // The shared downloader can reach the server a second time only if the first request released it.
    for (int request = 1; request <= 2; ++request) {
        expectLogMessage("Utilities.StateMachine.QGCStateMachine", QtWarningMsg, timeout);
        if (!translation) {
            expectLogMessage("ComponentInformation.RequestMetaDataTypeStateMachine", QtWarningMsg, QRegularExpression("failed to load metadata"));
        }
        requestMachine.request(param);
        QVERIFY_SIGNAL_COUNT_WAIT(connectionSpy, request, TestTimeout::mediumMs());
        QVERIFY(requestMachine.inProgress());
        QVERIFY(clock.advanceBy(std::chrono::milliseconds(timeoutMs)));
        QVERIFY_SIGNAL_COUNT_WAIT(completeSpy, request, TestTimeout::mediumMs());
        verifyExpectedLogMessage();
        if (!translation) {
            verifyExpectedLogMessage();
        }
        QCOMPARE(connectionSpy.count(), request);
    }

    if (translation) {
        FactMetaData* metadata = param->factMetaDataForName(QStringLiteral("TRANSLATED_PARAM"), FactMetaData::valueTypeFloat);
        QVERIFY(metadata);
        QCOMPARE(metadata->shortDescription(), QStringLiteral("In English"));
    }
}

// A state whose download cannot be started ends at once. What it leaves behind is not its own: the vehicle's FTP
// session is busy with a download of something else, which the state cancelled when it took it for its own.
void RequestMetaDataTypeStateMachineTest::_downloadThatCannotStartLeavesTheOneInProgress()
{
    auto* manager = vehicle()->compInfoManager();
    QVERIFY(manager);
    QVERIFY_TRUE_WAIT(!manager->inProgress(), TestTimeout::mediumMs());

    const QString uri = QStringLiteral("mftp://[;comp=1]parameter.json.xz");
    auto* param = manager->compInfoParam(MAV_COMP_ID_AUTOPILOT1);
    QVERIFY(param);
    // Random CRC so the file cache cannot satisfy the request
    param->setUriMetaData(uri, QRandomGenerator::global()->generate());

    // The first download owns the session until all its FTP bursts have been processed.
    FTPManager* const ftpManager = vehicle()->ftpManager();
    QSignalSpy downloadCompleteSpy(ftpManager, &FTPManager::downloadComplete);
    QVERIFY(ftpManager->download(MAV_COMP_ID_AUTOPILOT1, uri, tempDirPath()));

    const char* category = "ComponentInformation.RequestMetaDataTypeStateMachine";
    expectLogMessage(category, QtWarningMsg, QRegularExpression("FTPManager::downloadToTempFile returned failure"));
    expectLogMessage(category, QtWarningMsg, QRegularExpression("failed to load metadata"));
    RequestMetaDataTypeStateMachine requestMachine(manager, this);
    QSignalSpy completeSpy(&requestMachine, &RequestMetaDataTypeStateMachine::requestComplete);

    // Well before the state would have timed out
    requestMachine.request(param);
    QVERIFY(UnitTest::waitForSignal(completeSpy, TestTimeout::mediumMs(), QStringLiteral("requestComplete")));
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();
    QCOMPARE(downloadCompleteSpy.count(), 0);

    QVERIFY_SIGNAL_COUNT_WAIT(downloadCompleteSpy, 1, TestTimeout::longMs());
    QVERIFY(downloadCompleteSpy.first().at(1).toString().isEmpty());
}

void RequestMetaDataTypeStateMachineTest::_metadataUriNamingALocalFileIsNotRead_data()
{
    QTest::addColumn<QString>("uriForFile");

    QTest::newRow("path") << "%1";
    QTest::newRow("file URL") << "file://%1";
    // Not a URL that can be fetched, although it has the scheme
    QTest::newRow("malformed HTTP URL") << "http://bad host/..%1";
    QTest::newRow("credentials are not reported") << "https://user:secret@host:99999%1";
}

// The URI comes from the vehicle, and the downloader reads anything that is neither MAVLink FTP nor HTTP as a
// local file
void RequestMetaDataTypeStateMachineTest::_metadataUriNamingALocalFileIsNotRead()
{
    QFETCH(QString, uriForFile);

    auto* manager = vehicle()->compInfoManager();
    QVERIFY(manager);
    QVERIFY_TRUE_WAIT(!manager->inProgress(), TestTimeout::mediumMs());

    const QString metadataFile = tempFilePath(QStringLiteral("parameter.json"));
    QVERIFY(TestFixtures::writeFile(metadataFile, R"({"version":1,"parameters":[{"name":"LOCAL_FILE_PARAM","type":"Float","shortDesc":"From a local file"}]})"));

    auto* param = manager->compInfoParam(MAV_COMP_ID_AUTOPILOT1);
    QVERIFY(param);
    // Random CRC so the file cache cannot satisfy the request
    param->setUriMetaData(uriForFile.arg(metadataFile), QRandomGenerator::global()->generate());

    const char* category = "ComponentInformation.RequestMetaDataTypeStateMachine";
    expectLogMessage(category, QtWarningMsg, QRegularExpression("unsupported or malformed URI(?!.*secret)"));
    expectLogMessage(category, QtWarningMsg, QRegularExpression("failed to load metadata(?!.*secret)"));
    RequestMetaDataTypeStateMachine requestMachine(manager, this);
    QSignalSpy completeSpy(&requestMachine, &RequestMetaDataTypeStateMachine::requestComplete);

    requestMachine.request(param);
    QVERIFY(UnitTest::waitForSignal(completeSpy, TestTimeout::mediumMs(), QStringLiteral("requestComplete")));
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();

    FactMetaData* metadata = param->factMetaDataForName(QStringLiteral("LOCAL_FILE_PARAM"), FactMetaData::valueTypeFloat);
    QVERIFY(metadata);
    QVERIFY(metadata->shortDescription() != QStringLiteral("From a local file"));
}

void RequestMetaDataTypeStateMachineTest::_setUpTranslatedParameterMetadata(TestFixtures::LocalHttpTestServer& metadataServer, TestFixtures::LocalHttpTestServer& summaryServer,
                                                                            const QString& translationUrl)
{
    QVERIFY2(metadataServer.listen() && summaryServer.listen(), "Could not start local test HTTP server");
    const QString metadataUrl = metadataServer.url(QStringLiteral("/parameter.json"));
    const QString summaryUrl = summaryServer.url(QStringLiteral("/summary.json"));
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString generalFile = directory.filePath(QStringLiteral("general.json"));

    metadataServer.installHttpResponder(R"({"version":1,"translation":{"items":{"parameters":{"list":{"key":"name","translate":["shortDesc"]}}}},)"
                                        R"("parameters":[{"name":"TRANSLATED_PARAM","type":"Float","shortDesc":"In English"}]})");

    const QJsonObject summary{{QLocale::system().name(), QJsonObject{{QStringLiteral("url"), translationUrl}}}};
    summaryServer.installHttpResponder(QJsonDocument(summary).toJson());

    // Random CRC so the file cache cannot satisfy the request
    const QJsonObject parameterType{
        {QStringLiteral("type"), COMP_METADATA_TYPE_PARAMETER},
        {QStringLiteral("uri"), metadataUrl},
        {QStringLiteral("fileCrc"), static_cast<qint64>(QRandomGenerator::global()->generate())},
        {QStringLiteral("translationUri"), summaryUrl},
    };
    const QJsonObject generalMetadata{
        {QStringLiteral("version"), 1},
        {QStringLiteral("metadataTypes"), QJsonArray{parameterType}},
    };
    QVERIFY(TestFixtures::writeFile(generalFile, QJsonDocument(generalMetadata).toJson()));

    // A type has the URI of its translation from the general metadata only
    CompInfoGeneral general(MAV_COMP_ID_AUTOPILOT1, vehicle());
    general.setJson(generalFile);
    auto* const param = vehicle()->compInfoManager()->compInfoParam(MAV_COMP_ID_AUTOPILOT1);
    QVERIFY(param);
    general.setUris(*param);
    QCOMPARE(param->uriTranslation(), summaryUrl);
}

void RequestMetaDataTypeStateMachineTest::_metadataIsTranslatedForSystemLocale_data()
{
    QTest::addColumn<bool>("translationNamed");
    QTest::addColumn<bool>("translationReachable");

    QTest::newRow("the summary names a translation") << true << true;
    QTest::newRow("the summary names none") << false << false;
    QTest::newRow("the translation cannot be downloaded") << true << false;
}

// Metadata is translated unless the system locale is English, with the file that the translation summary names for
// the locale. The metadata, the summary and that file come from the downloader that takes every URI which is not
// MAVLink FTP. Without a translation the metadata is used as it was downloaded.
void RequestMetaDataTypeStateMachineTest::_metadataIsTranslatedForSystemLocale()
{
    QFETCH(bool, translationNamed);
    QFETCH(bool, translationReachable);

    auto* manager = vehicle()->compInfoManager();
    QVERIFY(manager);
    QVERIFY_TRUE_WAIT(!manager->inProgress(), TestTimeout::mediumMs());

    // What a missing translation logs depends on the locale: for an English one the summary is not read
    if (!translationNamed) {
        ignoreLogMessage("ComponentInformation.ComponentInformationTranslation", QtWarningMsg, QRegularExpression("has no url in translation json"));
    } else if (!translationReachable) {
        ignoreLogMessage("Utilities.QGCFileDownload", QtWarningMsg, QRegularExpression("Download error"));
        ignoreLogMessage("ComponentInformation.RequestMetaDataTypeStateMachine", QtWarningMsg, QRegularExpression("Metadata translation failed"));
    }

    TestFixtures::LocalHttpTestServer metadataServer;
    TestFixtures::LocalHttpTestServer summaryServer;
    TestFixtures::LocalHttpTestServer translationServer;
    QString translationUrl;
    if (translationNamed && translationReachable) {
        QVERIFY2(translationServer.listen(), "Could not start local test HTTP server");
        translationServer.installHttpResponder(
            R"(<?xml version="1.0" encoding="utf-8"?><!DOCTYPE TS><TS version="2.1"><context>)"
            R"(<name>/parameters/TRANSLATED_PARAM/shortDesc</name>)"
            R"(<message><source>In English</source><translation>Translated</translation></message>)"
            R"(</context></TS>)");
        translationUrl = translationServer.url(QStringLiteral("/translation.ts"));
    } else if (translationNamed) {
        // A port that nothing listens on
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        translationUrl = QStringLiteral("http://127.0.0.1:%1/translation.ts").arg(server.serverPort());
    }
    QVERIFY_NO_FAILURE(_setUpTranslatedParameterMetadata(metadataServer, summaryServer, translationUrl));
    const TestFixtures::TempLocationFixture tempLocation(tempDirPath());
    QVERIFY(!tempLocation.path().isEmpty());

    RequestMetaDataTypeStateMachine requestMachine(manager, this);
    QSignalSpy completeSpy(&requestMachine, &RequestMetaDataTypeStateMachine::requestComplete);

    // Well before the translation state would have timed out
    auto* param = manager->compInfoParam(MAV_COMP_ID_AUTOPILOT1);
    requestMachine.request(param);
    QVERIFY(UnitTest::waitForSignal(completeSpy, TestTimeout::mediumMs(), QStringLiteral("requestComplete")));
    QVERIFY(!requestMachine.inProgress());

    const bool translated = translationNamed && translationReachable && !systemLocaleIsEnglish();
    FactMetaData* metadata = param->factMetaDataForName(QStringLiteral("TRANSLATED_PARAM"), FactMetaData::valueTypeFloat);
    QVERIFY(metadata);
    QCOMPARE(metadata->shortDescription(), translated ? QStringLiteral("Translated") : QStringLiteral("In English"));
    QCOMPARE(QDir(tempLocation.path()).entryList(QDir::Files), QStringList());
}

// A request whose state has timed out stays outstanding in Vehicle. Its answer has to be dropped: it set the URI
// of whatever the machine was requesting by the time it came.
void RequestMetaDataTypeStateMachineTest::_answerAfterRequestTimeoutIsNotUsed()
{
    auto* manager = vehicle()->compInfoManager();
    QVERIFY(manager);
    QVERIFY_TRUE_WAIT(!manager->inProgress(), TestTimeout::mediumMs());

    // MockLink answers neither request, so the ack and the message below are the answer
    mockLink()->clearReceivedRequestMessageCounts();
    mockLink()->setRequestMessageNoResponse(MAVLINK_MSG_ID_COMPONENT_METADATA);
    mockLink()->setRequestMessageNoResponse(MAVLINK_MSG_ID_COMPONENT_INFORMATION);

    bool answerReceived = false;
    CompInfoGeneral general(MAV_COMP_ID_AUTOPILOT1, vehicle());
    ManualScheduler clock;
    RequestMetaDataTypeStateMachine requestMachine(manager, this, timeouts, &clock);
    QSignalSpy completeSpy(&requestMachine, &RequestMetaDataTypeStateMachine::requestComplete);
    connect(vehicle(), &Vehicle::mavlinkMessageReceived, &requestMachine, [&answerReceived](const mavlink_message_t& message) {
        if (message.msgid == MAVLINK_MSG_ID_COMPONENT_METADATA) {
            answerReceived = true;
        }
    });

    // Let Vehicle receive the ACK, then expire both request states while Vehicle is still waiting for the message.
    requestMachine.request(&general);
    QVERIFY(waitForCondition([&] { return mockLink()->receivedRequestMessageCount(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_COMPONENT_METADATA) > 0; }, TestTimeout::mediumMs(),
                             u"COMPONENT_METADATA request"));
    mockLink()->sendUnexpectedCommandAck(MAV_CMD_REQUEST_MESSAGE, MAV_RESULT_ACCEPTED);
    QVERIFY(waitForCondition([&] { return !vehicle()->isMavCommandPending(MAV_COMP_ID_AUTOPILOT1, MAV_CMD_REQUEST_MESSAGE); }, TestTimeout::mediumMs(), u"request ACK"));
    expectLogMessage("Utilities.StateMachine.QGCStateMachine", QtWarningMsg, timeoutMessage(QStringLiteral("RequestCompMetadata"), timeouts.compInfoRequest));
    QVERIFY(clock.advanceToNext(std::chrono::milliseconds(timeouts.compInfoRequest)));
    verifyExpectedLogMessage();

    // Vehicle queues the fallback behind the unanswered request. Only the state's deadline is active.
    QVERIFY(waitForCondition([&] { return clock.pendingCount() == 1; }, TestTimeout::mediumMs(), u"fallback deadline"));
    expectLogMessage("Utilities.StateMachine.QGCStateMachine", QtWarningMsg, timeoutMessage(QStringLiteral("RequestCompInfoDeprecated"), timeouts.compInfoRequest));
    expectLogMessage("ComponentInformation.RequestMetaDataTypeStateMachine", QtWarningMsg, QRegularExpression("failed to load metadata"));
    QVERIFY(clock.advanceToNext(std::chrono::milliseconds(timeouts.compInfoRequest)));
    QVERIFY_SIGNAL_COUNT_WAIT(completeSpy, 1, TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();
    QCOMPARE(mockLink()->receivedRequestMessageCount(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_COMPONENT_INFORMATION), 0);
    QVERIFY(general.uriMetaData().isEmpty());

    mavlink_message_t message{};
    const char uri[MAVLINK_MSG_COMPONENT_METADATA_FIELD_URI_LEN] = "mftp://late.json";
    (void) mavlink_msg_component_metadata_pack_chan(mockLink()->vehicleId(), MAV_COMP_ID_AUTOPILOT1, mockLink()->outgoingMavlinkChannel(), &message, 0, 0, uri);
    mockLink()->respondWithMavlinkMessage(message);
    // Vehicle hands a message to its requests before it announces it
    QVERIFY(waitForCondition([&] { return answerReceived; }, TestTimeout::mediumMs(), u"late COMPONENT_METADATA"));
    QTRY_COMPARE_WITH_TIMEOUT(mockLink()->receivedRequestMessageCount(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_COMPONENT_INFORMATION), 1, TestTimeout::mediumMs());
    QVERIFY(general.uriMetaData().isEmpty());
}

UT_REGISTER_TEST(RequestMetaDataTypeStateMachineTest)
