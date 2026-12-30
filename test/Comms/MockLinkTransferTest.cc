#include "MockLinkTransferTest.h"

#include <QtCore/QDeadlineTimer>
#include <QtCore/QRegularExpression>
#include <QtCore/QSet>

#include "LinkManager.h"
#include "MAVLinkLib.h"
#include "MAVLinkProtocol.h"
#include "MockLink.h"
#include "MockLinkFTP.h"
#include "Vehicle.h"

using Transfer = MockLink::Transfer;

namespace {

// The whole log takes two seconds, so it is still being sent while a test interrupts it
constexpr int kLogSize = 1000 * MAVLINK_MSG_LOG_DATA_FIELD_DATA_LEN;
constexpr int kLogPartPackets = 50;

// The messages are packed without a channel, whose sequence number belongs to the running application
template <typename Payload>
mavlink_message_t packed(uint16_t (*encode)(uint32_t, uint8_t, mavlink_status_t*, mavlink_message_t*, const Payload*), const Payload& payload)
{
    mavlink_status_t status{};
    mavlink_message_t message{};
    (void) encode(MAVLinkProtocol::instance()->getSystemId(), static_cast<uint8_t>(MAVLinkProtocol::getComponentId()), &status, &message, &payload);
    return message;
}

mavlink_message_t parameterListRequest(const MockLink& link)
{
    mavlink_param_request_list_t request{};
    request.target_system = link.vehicleId();
    request.target_component = MAV_COMP_ID_AUTOPILOT1;
    return packed(mavlink_msg_param_request_list_encode_status, request);
}

/// What QGC answers when its cache already has the parameters
mavlink_message_t parameterListCancel(const MockLink& link)
{
    mavlink_param_set_t request{};
    request.target_system = link.vehicleId();
    request.target_component = MAV_COMP_ID_AUTOPILOT1;
    request.param_type = MAV_PARAM_TYPE_UINT32;
    (void) qstrncpy(request.param_id, "_HASH_CHECK", sizeof(request.param_id));
    return packed(mavlink_msg_param_set_encode_status, request);
}

mavlink_message_t modesRequest(const MockLink& link)
{
    mavlink_command_long_t request{};
    request.target_system = link.vehicleId();
    request.target_component = MAV_COMP_ID_AUTOPILOT1;
    request.command = MAV_CMD_REQUEST_MESSAGE;
    request.param1 = MAVLINK_MSG_ID_AVAILABLE_MODES;
    return packed(mavlink_msg_command_long_encode_status, request);
}

mavlink_message_t logRequest(const MockLink& link, int bytes)
{
    mavlink_log_request_data_t request{};
    request.target_system = link.vehicleId();
    request.target_component = MAV_COMP_ID_AUTOPILOT1;
    request.count = static_cast<uint32_t>(bytes);
    return packed(mavlink_msg_log_request_data_encode_status, request);
}

mavlink_message_t wholeLogRequest(const MockLink& link)
{
    return logRequest(link, kLogSize);
}

mavlink_message_t logPartRequest(const MockLink& link)
{
    return logRequest(link, kLogPartPackets * MAVLINK_MSG_LOG_DATA_FIELD_DATA_LEN);
}

mavlink_message_t logCancel(const MockLink& link)
{
    mavlink_log_request_end_t request{};
    request.target_system = link.vehicleId();
    request.target_component = MAV_COMP_ID_AUTOPILOT1;
    return packed(mavlink_msg_log_request_end_encode_status, request);
}

using MakeRequest = mavlink_message_t (*)(const MockLink&);

/// Follows a transfer by the index and total that each of its messages carries
class Received : public QObject
{
public:
    Received(Vehicle* vehicle, Transfer transfer)
    {
        (void) connect(vehicle, &Vehicle::mavlinkMessageReceived, this, [this, transfer](const mavlink_message_t& message) { _add(transfer, message); });
    }

    int messages() const { return _messages; }
    bool complete() const { return (_total > 0) && (_indexes.size() == _total); }

private:
    void _add(Transfer transfer, const mavlink_message_t& message)
    {
        int index = 0;
        if ((transfer == Transfer::ParameterList) && (message.msgid == MAVLINK_MSG_ID_PARAM_VALUE)) {
            if (mavlink_msg_param_value_get_param_count(&message) == 0) {
                return;  // _HASH_CHECK, which ends the list without being in it
            }
            index = mavlink_msg_param_value_get_param_index(&message);
            _total = mavlink_msg_param_value_get_param_count(&message);
        } else if ((transfer == Transfer::StandardModes) && (message.msgid == MAVLINK_MSG_ID_AVAILABLE_MODES)) {
            index = mavlink_msg_available_modes_get_mode_index(&message);
            _total = mavlink_msg_available_modes_get_number_modes(&message);
        } else if ((transfer == Transfer::LogData) && (message.msgid == MAVLINK_MSG_ID_LOG_DATA)) {
            index = static_cast<int>(mavlink_msg_log_data_get_ofs(&message));
            _total = kLogPartPackets;
        } else {
            return;
        }
        ++_messages;
        (void) _indexes.insert(index);
    }

    QSet<int> _indexes;
    int _messages = 0;
    int _total = 0;
};

void addTransferColumns()
{
    QTest::addColumn<Transfer>("transfer");
    QTest::addColumn<MakeRequest>("request");
}

}  // namespace

void MockLinkTransferTest::_send(const QList<mavlink_message_t>& messages)
{
    QByteArray bytes;
    for (const mavlink_message_t& message : messages) {
        uint8_t buffer[MAVLINK_MAX_PACKET_LEN]{};
        const int length = mavlink_msg_to_send_buffer(buffer, &message);
        bytes.append(reinterpret_cast<const char*>(buffer), length);
    }
    _mockLink->mockLinkFTP()->setLogFiles({{QStringLiteral("log_0.ulg"), kLogSize, 0}});
    _mockLink->writeBytesThreadSafe(bytes.constData(), static_cast<int>(bytes.size()));
}

void MockLinkTransferTest::_verifyNoMoreBatches()
{
    const int batches = _mockLink->transferBatchCount();
    // Not a QSignalSpy: it records on the worker's thread, which can be in it when it is deleted here
    bool telemetryReceived = false;
    QObject context;
    (void) connect(_mockLink, &MockLink::bytesReceived, &context, [&telemetryReceived] { telemetryReceived = true; });
    // A tick of the 10 Hz telemetry lasts as long as 50 batches
    QVERIFY(waitForCondition([&telemetryReceived, firstTick = QDeadlineTimer(100)] { return firstTick.hasExpired() && telemetryReceived; }, TestTimeout::mediumMs(), u"telemetry"));
    _mockLink->waitForWorkerIdle();
    QCOMPARE(_mockLink->transferBatchCount(), batches);
}

void MockLinkTransferTest::_batchesStopWithTheTransfer_data()
{
    addTransferColumns();
    QTest::newRow("parameter list") << Transfer::ParameterList << MakeRequest(parameterListRequest);
    QTest::newRow("standard modes") << Transfer::StandardModes << MakeRequest(modesRequest);
    QTest::newRow("log data") << Transfer::LogData << MakeRequest(logPartRequest);
}

void MockLinkTransferTest::_batchesStopWithTheTransfer()
{
    QFETCH(Transfer, transfer);
    QFETCH(MakeRequest, request);

    QVERIFY_NO_FAILURE(_connectMockLinkNoInitialConnectSequence());
    QCOMPARE(_mockLink->transferBatchCount(), 0);

    // Twice, as the second request has to start the batches again
    for (int round = 1; round <= 2; ++round) {
        const Received received(_vehicle, transfer);
        _send({request(*_mockLink)});
        QVERIFY(waitForCondition([&received] { return received.complete(); }, TestTimeout::longMs(), u"transfer received"));
        QVERIFY(waitForCondition([this, transfer] { return !_mockLink->transferInProgress(transfer); }, TestTimeout::shortMs(), u"transfer ended"));
        _mockLink->waitForWorkerIdle();
        QVERIFY_NO_FAILURE(_verifyNoMoreBatches());
    }
}

void MockLinkTransferTest::_repeatedRequestStartsOver()
{
    QVERIFY_NO_FAILURE(_connectMockLinkNoInitialConnectSequence());
    const Received received(_vehicle, Transfer::LogData);
    _send({wholeLogRequest(*_mockLink)});
    QVERIFY(waitForCondition([&received] { return received.messages() > 0; }, TestTimeout::mediumMs(), u"first log data"));
    QVERIFY(_mockLink->transferInProgress(Transfer::LogData));

    const Received retried(_vehicle, Transfer::LogData);
    _send({logPartRequest(*_mockLink)});
    QVERIFY(waitForCondition([&retried] { return retried.complete(); }, TestTimeout::longMs(), u"requested part received"));
    QVERIFY(waitForCondition([this] { return !_mockLink->transferInProgress(Transfer::LogData); }, TestTimeout::shortMs(), u"transfer ended"));
    QVERIFY_NO_FAILURE(_verifyNoMoreBatches());
}

void MockLinkTransferTest::_cancelledTransferStops_data()
{
    addTransferColumns();
    QTest::addColumn<MakeRequest>("cancel");
    QTest::newRow("parameter list") << Transfer::ParameterList << MakeRequest(parameterListRequest) << MakeRequest(parameterListCancel);
    QTest::newRow("log data") << Transfer::LogData << MakeRequest(wholeLogRequest) << MakeRequest(logCancel);
}

void MockLinkTransferTest::_cancelledTransferStops()
{
    QFETCH(Transfer, transfer);
    QFETCH(MakeRequest, request);
    QFETCH(MakeRequest, cancel);

    QVERIFY_NO_FAILURE(_connectMockLinkNoInitialConnectSequence());
    const Received received(_vehicle, transfer);
    _send({request(*_mockLink), cancel(*_mockLink)});
    // The start of the batches was queued before the cancel, so one of them finds nothing left to send
    QVERIFY(waitForCondition([this] { return _mockLink->transferBatchCount() > 0; }, TestTimeout::mediumMs(), u"first batch"));
    QVERIFY(!_mockLink->transferInProgress(transfer));
    _mockLink->waitForWorkerIdle();
    QVERIFY_NO_FAILURE(_verifyNoMoreBatches());
    QVERIFY(!received.complete());
}

void MockLinkTransferTest::_highLatencyLinkServesOnlyModes()
{
    ignoreLogMessage("ComponentInformation.RequestMetaDataTypeStateMachine", QtWarningMsg, QRegularExpression("failed to load metadata"));
    auto* const mockConfig = new MockConfiguration(QStringLiteral("HighLatencyTransferMock"));
    mockConfig->setHighLatency(true);
    QVERIFY_NO_FAILURE(_connectMockLink([mockConfig] { return MockLink::startMockLink(mockConfig); }));

    const Received modes(_vehicle, Transfer::StandardModes);
    const Received parameters(_vehicle, Transfer::ParameterList);
    const Received log(_vehicle, Transfer::LogData);
    _send({parameterListRequest(*_mockLink), wholeLogRequest(*_mockLink), modesRequest(*_mockLink)});
    QVERIFY(waitForCondition([&modes] { return modes.complete(); }, TestTimeout::longMs(), u"modes received"));
    QVERIFY(!_mockLink->transferInProgress(Transfer::ParameterList));
    QVERIFY(!_mockLink->transferInProgress(Transfer::LogData));
    QCOMPARE(parameters.messages(), 0);
    QCOMPARE(log.messages(), 0);
}

void MockLinkTransferTest::_disconnectEndsTransfer()
{
    QVERIFY_NO_FAILURE(_connectMockLinkNoInitialConnectSequence());
    const Received received(_vehicle, Transfer::LogData);
    _send({wholeLogRequest(*_mockLink)});
    QVERIFY(waitForCondition([&received] { return received.messages() > 0; }, TestTimeout::mediumMs(), u"first log data"));
    QVERIFY(_mockLink->transferInProgress(Transfer::LogData));

    // Outlives the disconnect
    const SharedLinkInterfacePtr link = LinkManager::instance()->sharedLinkInterfacePointerForLink(_mockLink);
    QVERIFY(link);
    const MockLink* const mockLink = _mockLink;
    QVERIFY_NO_FAILURE(_disconnectMockLink());
    QVERIFY(!mockLink->transferInProgress(Transfer::LogData));
}

void MockLinkTransferTest::_modesNotAnnouncedWithoutConnectSequence()
{
    QVERIFY_NO_FAILURE(_connectMockLinkNoInitialConnectSequence());

    // Sent after the announcement in the 1 Hz telemetry
    bool telemetryReceived = false;
    QObject context;
    (void) connect(_vehicle, &Vehicle::mavlinkMessageReceived, &context,
                   [&telemetryReceived](const mavlink_message_t& message) { telemetryReceived |= (message.msgid == MAVLINK_MSG_ID_ESC_STATUS); });
    QVERIFY(waitForCondition([&telemetryReceived] { return telemetryReceived; }, TestTimeout::mediumMs(), u"1 Hz telemetry"));
    _mockLink->waitForWorkerIdle();
    QCOMPARE(_mockLink->receivedRequestMessageCount(MAVLINK_MSG_ID_AVAILABLE_MODES), 0);
}

UT_REGISTER_TEST(MockLinkTransferTest)
