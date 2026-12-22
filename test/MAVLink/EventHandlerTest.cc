#include "EventHandlerTest.h"

#include <QtCore/QFile>
#include <QtCore/QRegularExpression>
#include <QtCore/QStringList>
#include <QtCore/QTemporaryDir>

#include "EventHandler.h"
#include "LibEvents.h"
#include "MAVLinkLib.h"

namespace {

/// Events metadata with two components. libevents reads the autopilot (1) first: it supports the health and arming check protocol and puts custom mode 10 in mode group 0.
/// Component 2 has the given event groups.
QByteArray eventHandlerTestMetadata(const QByteArray& component2EventGroups)
{
    return QByteArrayLiteral(R"({"version": 2, "components": {)"
                             R"("1": {"namespace": "px4", "supported_protocols": ["health_and_arming_check"], "navigation_mode_groups": {"groups": {"0": [10]}}}, )"
                             R"("2": {"namespace": "camera", "event_groups": )") +
        component2EventGroups + QByteArrayLiteral("}}}");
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
    (void) mavlink_msg_event_pack(1, MAV_COMP_ID_AUTOPILOT1, &message, MAV_COMP_ID_ALL, 0, eventId, 1000, 0, logLevelsInfo, arguments);
    return message;
}

}  // namespace

void EventHandlerTest::_testSetMetadataFailedLoad_data()
{
    QTest::addColumn<QByteArray>("metadata");

    QTest::newRow("event key not a number") << eventHandlerTestMetadata(R"({"default": {"events": {"one": {"name": "done", "message": "Done"}}}})");
    QTest::newRow("event key out of range") << eventHandlerTestMetadata(R"({"default": {"events": {"99999999999999999999999": {"name": "done", "message": "Done"}}}})");
    QTest::newRow("event without message") << eventHandlerTestMetadata(R"({"default": {"events": {"1": {"name": "done"}}}})");
}

void EventHandlerTest::_testSetMetadataFailedLoad()
{
    QFETCH(QByteArray, metadata);

    // Given a metadata file that libevents rejects after it has read the autopilot component
    QTemporaryDir metadataDir;
    QVERIFY(metadataDir.isValid());
    const QString metadataFile = metadataDir.filePath(QStringLiteral("events.json"));
    QVERIFY(eventHandlerTestWriteFile(metadataFile, metadata));
    EventHandler handler(nullptr, QStringLiteral("dev"), [](auto) {}, [](auto&, uint32_t) {}, 255, MAV_COMP_ID_MISSIONPLANNER, 1, MAV_COMP_ID_AUTOPILOT1);
    expectLogMessage("MAVLink.LibEvents.EventHandler", QtWarningMsg, QRegularExpression(QStringLiteral("Failed to load events JSON metadata file, comp id: 1")));

    // When the handler loads it
    handler.setMetadata(metadataFile);

    // Then the log names the component, and nothing that libevents read before the failure is kept
    verifyExpectedLogMessage();
    QVERIFY(!handler.healthAndArmingChecksSupported());
    QCOMPARE(handler.getModeGroup(10), -1);
}

void EventHandlerTest::_testSetMetadataDeliversQueuedEvents_data()
{
    QTest::addColumn<QByteArray>("failedMetadata");
    QTest::addColumn<QByteArray>("metadata");
    QTest::addColumn<QStringList>("messages");

    // QGC's formatters turn the parameter and the URL into HTML links and escape the rest, and the "normal" profile leaves out the developer text
    const QByteArray events = R"({"events": {"1": {"name": "check", "message": "Check <param>COM_ARM_WO_GPS</param> & )"
                              R"(<a href=\"https://docs.px4.io\">the guide</a><profile name=\"dev\"> (dev)</profile>"}}})";
    const QStringList messages{QStringLiteral(R"(Check <a href="param://COM_ARM_WO_GPS">COM_ARM_WO_GPS</a> &amp; <a href="https://docs.px4.io">the guide</a>)")};

    QTest::newRow("events") << QByteArray() << eventHandlerTestMetadata(R"({"default": )" + events + "}") << messages;
    QTest::newRow("events, then a group without any") << QByteArray() << eventHandlerTestMetadata(R"({"default": )" + events + R"(, "empty": {}})") << messages;
    QTest::newRow("events after a failed load") << eventHandlerTestMetadata(R"({"default": {"events": {"1": {"name": "done"}}}})")
                                                << eventHandlerTestMetadata(R"({"default": )" + events + "}") << messages;
    QTest::newRow("no events") << QByteArray() << eventHandlerTestMetadata(R"({"default": {"events": {}}})") << QStringList();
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
        nullptr, QStringLiteral("normal"), [&delivered](std::unique_ptr<events::parser::ParsedEvent> event) { delivered.append(QString::fromStdString(event->message())); },
        [](auto&, uint32_t) {}, 255, MAV_COMP_ID_MISSIONPLANNER, 1, MAV_COMP_ID_AUTOPILOT1);
    handler.handleEvents(eventHandlerTestEvent());
    if (!failedMetadata.isEmpty()) {
        const QString failedMetadataFile = metadataDir.filePath(QStringLiteral("failed.json"));
        QVERIFY(eventHandlerTestWriteFile(failedMetadataFile, failedMetadata));
        expectLogMessage("MAVLink.LibEvents.EventHandler", QtWarningMsg, QRegularExpression(QStringLiteral("Failed to load events JSON metadata file, comp id: 1")));
        handler.setMetadata(failedMetadataFile);
        verifyExpectedLogMessage();
    }
    QVERIFY(delivered.isEmpty());

    // When the handler loads the metadata
    handler.setMetadata(metadataFile);

    // Then the queued event reaches the callback if the file defines it, formatted for the handler's profile, and the autopilot's protocols and mode groups are available
    QCOMPARE(delivered, messages);
    QVERIFY(handler.healthAndArmingChecksSupported());
    QCOMPARE(handler.getModeGroup(10), 0);
}

UT_REGISTER_TEST_LIGHTWEIGHT(EventHandlerTest, TestLabel::Unit)
