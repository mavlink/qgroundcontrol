#include "EventHandlerTest.h"

#include <QtCore/QFile>
#include <QtCore/QRegularExpression>
#include <QtCore/QStringList>
#include <QtCore/QTemporaryDir>

#include "EventHandler.h"
#include "LibEvents.h"
#include "MAVLinkLib.h"

namespace {

/// Events metadata with two components. libevents reads the autopilot (1) first: it supports the health and arming
/// check protocol and puts custom mode 10 in mode group 0. Component 2 holds the given "events" member.
QByteArray eventHandlerTestMetadata(const char* component2Events)
{
    return QByteArrayLiteral(R"({"version": 2, "components": {)"
                             R"("1": {"namespace": "px4", "supported_protocols": ["health_and_arming_check"], )"
                             R"("navigation_mode_groups": {"groups": {"0": [10]}}}, )"
                             R"("2": {"namespace": "camera", "event_groups": {"default": {"events": )") +
           QByteArray(component2Events) + QByteArrayLiteral("}}}}}");
}

bool eventHandlerTestWriteFile(const QString& path, const QByteArray& contents)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && (file.write(contents) == contents.size());
}

/// EVENT message that the autopilot of system 1 broadcasts for event "1" of component 2
mavlink_message_t eventHandlerTestEvent()
{
    constexpr uint32_t eventId = (2u << 24) | 1u;  // component in the top byte
    constexpr uint8_t logLevelsInfo = 0x66;
    const uint8_t arguments[MAVLINK_MSG_EVENT_FIELD_ARGUMENTS_LEN]{};
    mavlink_message_t message{};
    (void) mavlink_msg_event_pack(1, MAV_COMP_ID_AUTOPILOT1, &message, MAV_COMP_ID_ALL, 0, eventId, 1000, 0,
                                  logLevelsInfo, arguments);
    return message;
}

}  // namespace

void EventHandlerTest::_testSetMetadataDropsFailedLoad_data()
{
    QTest::addColumn<QByteArray>("metadata");
    QTest::addColumn<QString>("failure");

    // The pinned libevents throws std::invalid_argument and std::out_of_range from std::stoul on these event keys
    // (mavlink/libevents#19). Once libevents rejects such keys itself, the load returns false instead.
    QTest::newRow("event key not a number")
        << eventHandlerTestMetadata(R"({"one": {"name": "done", "message": "Done"}})")
        << QStringLiteral("exception: .*stoul.*|invalid definitions");
    QTest::newRow("event key out of range")
        << eventHandlerTestMetadata(R"({"99999999999999999999999": {"name": "done", "message": "Done"}})")
        << QStringLiteral("exception: .*stoul.*|invalid definitions");
    QTest::newRow("event without message")
        << eventHandlerTestMetadata(R"({"1": {"name": "done"}})") << QStringLiteral("invalid definitions");
}

void EventHandlerTest::_testSetMetadataDropsFailedLoad()
{
    QFETCH(QByteArray, metadata);
    QFETCH(QString, failure);

    // Given a metadata file that fails to load after libevents has read the autopilot component
    QTemporaryDir metadataDir;
    QVERIFY(metadataDir.isValid());
    const QString metadataFile = metadataDir.filePath(QStringLiteral("events.json"));
    QVERIFY(eventHandlerTestWriteFile(metadataFile, metadata));
    EventHandler handler(
        nullptr, QStringLiteral("dev"), [](auto) {}, [](auto&, uint32_t) {}, 255, MAV_COMP_ID_MISSIONPLANNER, 1,
        MAV_COMP_ID_AUTOPILOT1);
    expectLogMessage(
        "MAVLink.LibEvents.EventHandler", QtWarningMsg,
        QRegularExpression(
            QStringLiteral("Failed to load events JSON metadata file: \"(?:%1)\" comp id: 1").arg(failure)));

    // When the handler loads it
    handler.setMetadata(metadataFile);

    // Then the warning names the component and the failure, and nothing libevents read before the failure is kept
    verifyExpectedLogMessage();
    QVERIFY(!handler.healthAndArmingChecksSupported());
    QCOMPARE(handler.getModeGroup(10), -1);
}

void EventHandlerTest::_testSetMetadataDeliversQueuedEvents_data()
{
    QTest::addColumn<QByteArray>("failedMetadata");
    QTest::addColumn<QByteArray>("metadata");
    QTest::addColumn<QStringList>("messages");

    // QGC's formatters turn the parameter and the URL into HTML links and escape the rest, and the "normal" profile
    // leaves out the developer text
    const QByteArray eventMetadata = eventHandlerTestMetadata(
        R"({"1": {"name": "check", "message": "Check <param>COM_ARM_WO_GPS</param> & )"
        R"(<a href=\"https://docs.px4.io\">the guide</a><profile name=\"dev\"> (dev)</profile>"}})");
    const QStringList eventMessages{QStringLiteral(R"(Check <a href="param://COM_ARM_WO_GPS">COM_ARM_WO_GPS</a> )"
                                                   R"(&amp; <a href="https://docs.px4.io">the guide</a>)")};

    QTest::newRow("first load") << QByteArray() << eventMetadata << eventMessages;
    QTest::newRow("load after a failed load")
        << eventHandlerTestMetadata(R"({"1": {"name": "done"}})") << eventMetadata << eventMessages;
    QTest::newRow("file without events") << QByteArray() << eventHandlerTestMetadata("{}") << QStringList();
}

void EventHandlerTest::_testSetMetadataDeliversQueuedEvents()
{
    QFETCH(QByteArray, failedMetadata);
    QFETCH(QByteArray, metadata);
    QFETCH(QStringList, messages);

    // Given an event that the autopilot sent before its metadata loaded, and a failed load if the row has one
    QTemporaryDir metadataDir;
    QVERIFY(metadataDir.isValid());
    const QString metadataFile = metadataDir.filePath(QStringLiteral("events.json"));
    QVERIFY(eventHandlerTestWriteFile(metadataFile, metadata));
    QStringList delivered;
    // "normal" because libevents defaults to "dev": the message shows that the parser has the handler's profile
    EventHandler handler(
        nullptr, QStringLiteral("normal"),
        [&delivered](std::unique_ptr<events::parser::ParsedEvent> event) {
            delivered.append(QString::fromStdString(event->message()));
        },
        [](auto&, uint32_t) {}, 255, MAV_COMP_ID_MISSIONPLANNER, 1, MAV_COMP_ID_AUTOPILOT1);
    handler.handleEvents(eventHandlerTestEvent());
    if (!failedMetadata.isEmpty()) {
        const QString failedMetadataFile = metadataDir.filePath(QStringLiteral("failed.json"));
        QVERIFY(eventHandlerTestWriteFile(failedMetadataFile, failedMetadata));
        expectLogMessage("MAVLink.LibEvents.EventHandler", QtWarningMsg,
                         QRegularExpression(QStringLiteral("invalid definitions")));
        handler.setMetadata(failedMetadataFile);
        verifyExpectedLogMessage();
    }
    QVERIFY(delivered.isEmpty());

    // When the handler loads the metadata
    handler.setMetadata(metadataFile);

    // Then the queued event reaches the callback if the file defines events, formatted with QGC's formatters for the
    // handler's profile, and the autopilot's protocols and mode groups are available
    QCOMPARE(delivered, messages);
    QVERIFY(handler.healthAndArmingChecksSupported());
    QCOMPARE(handler.getModeGroup(10), 0);
}

UT_REGISTER_TEST(EventHandlerTest, TestLabel::Unit)
