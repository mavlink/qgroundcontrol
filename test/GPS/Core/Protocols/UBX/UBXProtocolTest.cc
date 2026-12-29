#include "UBXProtocolTest.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <functional>
#include <iterator>
#include <limits>
#include <numbers>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include <QtCore/QtMessageHandler>

#include "GPSCancellation.h"
#include "GPSDecodedData.h"
#include "GPSProtocolRuntime.h"
#include "GPSReceiverFamilies.h"
#include "GPSTime.h"
#include "LittleEndian.h"
#include "NMEASentence.h"
#include "Protocols/Support/GPSBaseStationConfigs.h"
#include "Protocols/Support/GPSProtocolTestBase.h"
#include "Protocols/Support/ReceiverBench.h"
#include "Protocols/Support/ScriptedReceiver.h"
#include "Protocols/Support/UBXReceiverModel.h"
#include "Protocols/fixtures/GPSFixtureExpectations.h"
#include "Protocols/fixtures/UBXConfigKeyExpectations.h"
#include "RTCMFramer.h"
#include "UBX/UBXConfigKeys.h"
#include "UBX/UBXFrame.h"
#include "UBX/UBXMessageSchema.h"
#include "UBX/UBXPlan.h"
#include "UBX/UBXProtocol.h"

using namespace std::chrono_literals;
using namespace GPSTest;

namespace {

using Bytes = std::vector<uint8_t>;
namespace Cfg = UBX::Cfg;
namespace Msg = UBX::Msg;

bool validPayload(uint16_t message, std::span<const uint8_t> payload)
{
    return UBX::validPayload(message, payload, UBX::messageSchema(message));
}

using SurveyReply = UBXReceiverModel::SurveyReply;

constexpr uint8_t FIX_OK = 0x01;
constexpr unsigned SPOOF_DETECTION_SHIFT = 3;

template <typename Key, typename Value>
concept ValsetValue = requires(Key key, Value value) { UBX::Plan::ValsetItem{key, value}; };
// A plan value has its key's type; a value wider than the key's size bits does not compile.
static_assert(ValsetValue<UBX::CfgKey<uint16_t>, uint16_t> && ValsetValue<UBX::MsgOutKey, uint8_t>);
static_assert(!ValsetValue<UBX::CfgKey<uint16_t>, uint32_t> && !ValsetValue<UBX::CfgKey<int8_t>, int32_t>);
static_assert(!ValsetValue<UBX::MsgOutKey, unsigned>);

bool failed(const GPSProtocolRuntime& runtime)
{
    return runtime.error() != GPSProtocolError::None;
}

bool positionUpdated(GPSReceiveUpdates updates)
{
    return updates.testFlag(GPSReceiveUpdate::Position);
}

/// Calls a hook for each protocol warning while alive, after the handler installed earlier has seen it.
class WarningHook
{
public:
    explicit WarningHook(std::function<void(const QString&)> hook)
    {
        s_hook = std::move(hook);
        s_previous = qInstallMessageHandler(&WarningHook::_handle);
    }

    ~WarningHook()
    {
        qInstallMessageHandler(s_previous);
        s_hook = {};
    }

    WarningHook(const WarningHook&) = delete;
    WarningHook& operator=(const WarningHook&) = delete;

private:
    static void _handle(QtMsgType type, const QMessageLogContext& context, const QString& text)
    {
        if (s_previous) {
            s_previous(type, context, text);
        }
        if (type == QtWarningMsg && s_hook) {
            s_hook(text);
        }
    }

    static inline std::function<void(const QString&)> s_hook;
    static inline QtMessageHandler s_previous = nullptr;
};

using UBXReceiver = ModelReceiver<UBXReceiverModel>;

/// Runtime services over @a receiver as these suites drive it: the model's write failures apply, a read that returns
/// data takes a millisecond, one that times out passes its deadline, and each wait counts as a transport operation.
GPSRuntimeIO ubxLink(UBXReceiver& receiver)
{
    auto& model = receiver.model;
    auto& clock = receiver.clock;
    receiver.setWriteHandler([&model](const QByteArray& bytes, const ScriptedReceiver::WriteContext&) { return model.interceptWrite(bytes); });
    auto link = receiver.io();
    link.clock.wait = [&model, &clock](std::chrono::microseconds delay) {
        ++model.transportOperations;
        clock.advanceBy(delay);
        return true;
    };
    link.read = [&clock, read = std::move(link.read)](std::span<uint8_t> bytes, GPSDeadline deadline) {
        const auto readResult = read(bytes, deadline);
        if (readResult.status == GPSReadStatus::TimedOut) {
            clock.advanceTo(deadline.untilUs + 1);
        } else {
            clock.advanceBy(1000);
        }
        return readResult;
    };
    return link;
}

struct Fixture
{
    GPSProtocolLogCapture log;
    UBXReceiver receiver;
    GPSProtocolRuntime driver;
    GPSBaseStationConfig base = surveyInBase(1.25, 60s);

    explicit Fixture(GPSTestClock& clock)
        : receiver(clock)
        , driver(UBX::FAMILY, ubxLink(receiver), receiver.observer())
    {
        clock.reset();
        log.clear();
    }

    /// The commands of the latest configure().
    const std::vector<GPSConfigurationEvidence>& evidence() const { return receiver.log.commands; }

    bool configure()
    {
        unsigned baudrate = 115200;
        receiver.log.commands.clear();
        return driver.configure({.base = base}, baudrate);
    }

    void success(unsigned expectedSurveyPolls)
    {
        QVERIFY(configure());
        QVERIFY(driver.receiverReady());
        QCOMPARE(receiver.model.modes, std::vector<uint32_t>({0, 1}));
        QCOMPARE(receiver.model.surveyPolls, expectedSurveyPolls);
        QCOMPARE(receiver.model.starts, 1);
        QCOMPARE(receiver.model.startSettings.at(Cfg::TMODE_SVIN_MIN_DUR.id), 60);
        QCOMPARE(receiver.model.startSettings.at(Cfg::TMODE_SVIN_ACC_LIMIT.id), 12500);
        QCOMPARE(receiver.model.startSettings.at(Cfg::MSGOUT_UBX_NAV_SVIN.port(UBX::MsgOutPort::UART1).id), 5);
        QCOMPARE(receiver.model.startSettings.at(Cfg::MSGOUT_UBX_NAV_SVIN.port(UBX::MsgOutPort::USB).id), 5);
        QCOMPARE(receiver.log.count<GPSSurveyReport>(), 0);
        QCOMPARE(receiver.model.rtcmEnables, 0);
    }

    void timeout()
    {
        QVERIFY(!configure());
        QVERIFY(!driver.receiverReady());
        QCOMPARE(receiver.model.modes, std::vector<uint32_t>({0}));
        QCOMPARE(receiver.model.starts, 0);
        QVERIFY(receiver.model.surveyPolls > 1 && receiver.model.surveyPolls <= 31);
        const auto waited = std::chrono::microseconds(receiver.clock.nowUs() - receiver.model.disabledAt);
        constexpr auto timeout = UBX::Plan::GNSS_RESTART_SETTLE + UBX::Plan::SURVEY_STOP_TIMEOUT;
        QCOMPARE_GE(waited, timeout);
        QCOMPARE_LT(waited, timeout + 300ms);
        QCOMPARE(receiver.log.count<GPSSurveyReport>(), 0);
        QCOMPARE(receiver.model.rtcmEnables, 0);
    }
};

void integrityReceipts(GPSTestClock& clock)
{
    Fixture f(clock);
    QVERIFY(f.configure());
    Bytes mon_rf(UBX::WIRE_SIZE<UBX::MonRf>, 0);
    mon_rf[1] = 1;
    mon_rf[5] = 3;
    f.receiver.model.queueBytes(ubxFrame(Msg::MON_RF.value(), mon_rf));
    f.driver.receive(100ms);
    QCOMPARE(f.receiver.log.count<GPSIntegrityReport>(), 1);
    QCOMPARE(f.receiver.log.position.navigation.timestampUs, 0);
    QCOMPARE(f.receiver.log.latest<GPSIntegrityReport>().jamming.state, GPSIntegrityReport::JammingState::Critical);
    const auto rf_stamp = f.receiver.log.latest<GPSIntegrityReport>().jamming.timestampUs;
    QCOMPARE_NE(rf_stamp, 0);

    Bytes nav_status(UBX::WIRE_SIZE<UBX::NavStatus>, 0);
    nav_status[7] = 1 << SPOOF_DETECTION_SHIFT;
    f.receiver.model.queueBytes(ubxFrame(Msg::NAV_STATUS.value(), nav_status));
    f.driver.receive(100ms);
    const auto spoof_stamp = f.receiver.log.latest<GPSIntegrityReport>().spoofing.timestampUs;
    QCOMPARE_NE(spoof_stamp, 0);
    QCOMPARE(f.receiver.log.latest<GPSIntegrityReport>().jamming.timestampUs, rf_stamp);

    Bytes pvt(UBX::WIRE_SIZE<UBX::NavPvt>, 0);
    pvt[20] = 3;
    pvt[21] = 1;
    uint32_t tow = 0;
    for (int i = 0; i < 10; ++i) {
        clock.advanceBy(1000000);
        f.receiver.model.queueBytes(ubxNavigationEpoch(pvt, tow += 1000));
        QVERIFY(positionUpdated(f.driver.receive(100ms)));
        QVERIFY(f.receiver.log.position.navigation.timestampUs > rf_stamp);
        QCOMPARE(f.receiver.log.latest<GPSIntegrityReport>().jamming.timestampUs, rf_stamp);
        QCOMPARE(f.receiver.log.latest<GPSIntegrityReport>().spoofing.timestampUs, spoof_stamp);
    }
    Bytes corrupt = ubxFrame(Msg::MON_RF.value(), mon_rf);
    corrupt.back() ^= 0xff;
    f.receiver.model.queueBytes(corrupt);
    f.driver.receive(100ms);
    QCOMPARE(f.receiver.log.latest<GPSIntegrityReport>().jamming.timestampUs, rf_stamp);
    f.receiver.model.queueBytes(ubxFrame(Msg::MON_RF.value(), mon_rf));
    f.driver.receive(100ms);
    QCOMPARE(f.receiver.log.latest<GPSIntegrityReport>().jamming.state, GPSIntegrityReport::JammingState::Critical);
    QVERIFY(f.receiver.log.latest<GPSIntegrityReport>().jamming.timestampUs > rf_stamp);

    Bytes sec_sig(4, 0);
    sec_sig[0] = 2;
    sec_sig[1] = 1 | (3 << 1);
    f.receiver.model.queueBytes(ubxFrame(Msg::SEC_SIG.value(), sec_sig));
    f.driver.receive(100ms);
    QCOMPARE(f.receiver.log.latest<GPSIntegrityReport>().jamming.state, GPSIntegrityReport::JammingState::Critical);
    const auto sec_stamp = f.receiver.log.latest<GPSIntegrityReport>().jamming.timestampUs;
    clock.advanceBy(6000000);
    f.receiver.model.queueBytes(ubxNavigationEpoch(pvt, tow += 1000));
    QVERIFY(positionUpdated(f.driver.receive(100ms)));
    QCOMPARE(f.receiver.log.latest<GPSIntegrityReport>().jamming.timestampUs, sec_stamp);
    f.receiver.model.queueBytes(ubxFrame(Msg::SEC_SIG.value(), sec_sig));
    f.driver.receive(100ms);
    QCOMPARE(f.receiver.log.latest<GPSIntegrityReport>().jamming.state, GPSIntegrityReport::JammingState::Critical);
    QVERIFY(f.receiver.log.latest<GPSIntegrityReport>().jamming.timestampUs > sec_stamp);
}

void correctionConstellations(GPSTestClock&)
{
    namespace Plan = UBX::Plan;
    for (bool compact : {false, true}) {
        for (int mask = 0; mask < 8; ++mask) {
            const GPSBaseStationConfig base{.compactObservations = compact, .correctionConstellations = GPSCorrectionConstellations::fromInt(mask)};
            const auto modern = Plan::rtcmOutput(base);
            const auto legacy = Plan::legacyRTCMOutput(base);
            // GPS, GLONASS, GLONASS biases, Galileo and BeiDou.
            const std::array enabled{true, bool(mask & 1), bool(mask & 1), bool(mask & 2), bool(mask & 4)};
            for (size_t i = 0; i < enabled.size(); ++i) {
                QCOMPARE(modern.items[i + 2].value, enabled[i] ? 1u : 0u);
                QCOMPARE(legacy[i + 1].rate.rate, enabled[i] ? 1 : 0);
                QCOMPARE(legacy[i + 1].content == Plan::RTCMContent::Observations, enabled[i] && i != 2);
            }
        }
    }
}

/// The decoder handles every message the configuration plan enables; it drops any other.
void planOutputDecoded(GPSTestClock&)
{
    namespace Plan = UBX::Plan;
    const auto decoded = [](UBX::MessageId message) {
        const auto& navigation = UBX::Protocol::NAVIGATION_MESSAGES;
        return message.cls == UBX::MsgClass::RTCM3 || message.value() == Msg::NAV_EOE.value() || message.value() == Msg::NAV_SVIN.value() ||
            std::ranges::find(navigation, message.value(), &UBX::MessageId::value) != navigation.end();
    };
    // CFG-MSGOUT keys do not name their message, so the keys the plan enables are paired with them here.
    const std::array<std::pair<UBX::MsgOutKey, UBX::MessageId>, 9> ubxOutputs{{
        {Cfg::MSGOUT_UBX_NAV_PVT, Msg::NAV_PVT},
        {Cfg::MSGOUT_UBX_NAV_HPPOSLLH, Msg::NAV_HPPOSLLH},
        {Cfg::MSGOUT_UBX_NAV_DOP, Msg::NAV_DOP},
        {Cfg::MSGOUT_UBX_NAV_SAT, Msg::NAV_SAT},
        {Cfg::MSGOUT_UBX_NAV_STATUS, Msg::NAV_STATUS},
        {Cfg::MSGOUT_UBX_NAV_EOE, Msg::NAV_EOE},
        {Cfg::MSGOUT_UBX_NAV_SVIN, Msg::NAV_SVIN},
        {Cfg::MSGOUT_UBX_MON_RF, Msg::MON_RF},
        {Cfg::MSGOUT_UBX_SEC_SIG, Msg::SEC_SIG},
    }};
    const std::array rtcmOutputs{
        Cfg::MSGOUT_RTCM_3X_TYPE1005, Cfg::MSGOUT_RTCM_3X_TYPE1074, Cfg::MSGOUT_RTCM_3X_TYPE1077, Cfg::MSGOUT_RTCM_3X_TYPE1084, Cfg::MSGOUT_RTCM_3X_TYPE1087,
        Cfg::MSGOUT_RTCM_3X_TYPE1094, Cfg::MSGOUT_RTCM_3X_TYPE1097, Cfg::MSGOUT_RTCM_3X_TYPE1124, Cfg::MSGOUT_RTCM_3X_TYPE1127, Cfg::MSGOUT_RTCM_3X_TYPE1230};
    std::vector<Plan::ValsetBatch> batches{Plan::surveyIn({.accuracyMeters = 1, .duration = 60s}), Plan::rtcmOutput({}), Plan::rtcmOutput({.compactObservations = true})};
    for (const auto& profile : UBX::RECEIVER_PROFILES) {
        std::ranges::move(Plan::messageOutput({profile}), std::back_inserter(batches));
    }
    for (const auto& batch : batches) {
        for (const auto& item : batch.items) {
            if (!item.msgOut || item.value == Plan::NO_OUTPUT || std::ranges::find(rtcmOutputs, item.key, [](UBX::MsgOutKey key) { return key.i2c.id; }) != rtcmOutputs.end()) {
                continue;
            }
            const auto output = std::ranges::find(ubxOutputs, item.key, [](const auto& pair) { return pair.first.i2c.id; });
            QVERIFY2(output != ubxOutputs.end(), qPrintable(QString::number(item.key, 16)));
            QVERIFY2(decoded(output->second), qPrintable(QString::number(output->second.value(), 16)));
        }
    }
    std::vector<Plan::MessageRate> legacy{Plan::LEGACY_SURVEY_STATUS};
    std::ranges::copy(Plan::legacyMessageOutput(), std::back_inserter(legacy));
    std::ranges::copy(Plan::legacyBaseStatus(), std::back_inserter(legacy));
    for (const bool compact : {false, true}) {
        for (const auto& output : Plan::legacyRTCMOutput({.compactObservations = compact})) {
            legacy.push_back(output.rate);
        }
    }
    for (const auto& rate : legacy) {
        QVERIFY2(rate.rate == Plan::NO_OUTPUT || decoded(rate.message), qPrintable(QString::number(rate.message.value(), 16)));
    }
}

/// The integrity report @a frame publishes on an offline decoder, if any.
std::optional<GPSIntegrityReport> integrityOf(GPSProtocolRuntime& driver, const Bytes& frame)
{
    for (const auto& event : driver.decode(frame).events) {
        if (const auto* report = std::get_if<GPSIntegrityReport>(&event)) {
            return *report;
        }
    }
    return std::nullopt;
}

/// MON-RF whose RF blocks report @a antennaStatuses, each as antStatus at block offset 2, and @a jammingStates, each
/// as jammingState in bits 1..0 of the block flags at offset 1 (0 for blocks it doesn't cover).
Bytes monRfFrame(const std::vector<uint8_t>& antennaStatuses, const std::vector<uint8_t>& jammingStates = {})
{
    constexpr size_t block = UBX::WIRE_SIZE<UBX::MonRfBlock>;
    Bytes payload(UBX::WIRE_SIZE<UBX::MonRf> + block * (antennaStatuses.size() - 1), 0);
    payload[1] = static_cast<uint8_t>(antennaStatuses.size());
    for (size_t index = 0; index < antennaStatuses.size(); ++index) {
        payload[4 + index * block + 1] = index < jammingStates.size() ? jammingStates[index] : 0;
        payload[4 + index * block + 2] = antennaStatuses[index];
        payload[4 + index * block + 3] = 1;  // antPower ON
    }
    return ubxFrame(Msg::MON_RF.value(), payload);
}

/// MON-HW with aStatus at offset 20 and jammingState in bits 3..2 of the flags at offset 22.
Bytes monHwFrame(uint8_t antennaStatus, uint8_t jamming)
{
    Bytes payload(UBX::WIRE_SIZE<UBX::MonHw>, 0);
    payload[20] = antennaStatus;
    payload[21] = 1;                                            // aPower ON
    payload[22] = static_cast<uint8_t>((jamming << 2) | 0x13);  // rtcCalib, safeBoot and xtalAbsent are not read
    return ubxFrame(Msg::MON_HW.value(), payload);
}

void antennaStates(GPSTestClock& clock)
{
    using Antenna = GPSIntegrityReport::AntennaState;
    LoggedRuntime driver(UBX::FAMILY, makeGPSRuntimeTestIO(clock));
    driver->armNavigationDecode();

    const struct
    {
        std::vector<uint8_t> blocks;
        Antenna expected;
    } rf[] = {
        // INIT, DONTKNOW and reserved values leave the antenna unknown.
        {{0}, Antenna::Unknown},
        {{1}, Antenna::Unknown},
        {{2}, Antenna::Ok},
        {{3}, Antenna::Short},
        {{4}, Antenna::Open},
        {{5}, Antenna::Unknown},
        // F9P reports two RF blocks and X20 three; the worst state any of them reports stands.
        {{2, 4}, Antenna::Open},
        {{4, 3}, Antenna::Short},
        {{1, 2}, Antenna::Ok},
        {{0, 1, 1}, Antenna::Unknown},
        {{2, 2, 3}, Antenna::Short},
    };

    for (const auto& [blocks, expected] : rf) {
        clock.advanceBy(1000);
        const auto report = integrityOf(*driver, monRfFrame(blocks));
        QVERIFY(report);
        QCOMPARE(report->antenna.state, expected);
        QCOMPARE(report->antenna.timestampUs, clock.nowUs());
    }
    // Each block has its own jamming monitor too; the worst state any of them reports stands.
    using Jamming = GPSIntegrityReport::JammingState;

    const struct
    {
        std::vector<uint8_t> blocks;
        Jamming expected;
    } jammed[] = {
        {{1, 2}, Jamming::Warning}, {{3, 1}, Jamming::Critical}, {{1, 2, 3}, Jamming::Critical}, {{0, 1}, Jamming::Ok}, {{0, 0}, Jamming::Unknown},
    };

    for (const auto& [blocks, expected] : jammed) {
        const auto report = integrityOf(*driver, monRfFrame(std::vector<uint8_t>(blocks.size(), 2), blocks));
        QVERIFY(report);
        QCOMPARE(report->jamming.state, expected);
    }

    for (const auto& [status, expected] :
         {std::pair{uint8_t{0}, Antenna::Unknown}, {uint8_t{1}, Antenna::Unknown}, {uint8_t{2}, Antenna::Ok}, {uint8_t{3}, Antenna::Short}, {uint8_t{4}, Antenna::Open}}) {
        clock.advanceBy(1000);
        const auto report = integrityOf(*driver, monHwFrame(status, 0));
        QVERIFY(report);
        QCOMPARE(report->antenna.state, expected);
        QCOMPARE(report->antenna.timestampUs, clock.nowUs());
    }
    // Legacy receivers report jamming in MON-HW, as MON-RF does.
    for (uint8_t jamming = 0; jamming < 4; ++jamming) {
        const auto report = integrityOf(*driver, monHwFrame(2, jamming));
        QVERIFY(report);
        QCOMPARE(report->jamming.state, GPSIntegrityReport::jammingStateFromValue(jamming));
    }
    // SEC-SIG supersedes the jamming state of both; the antenna still follows MON-HW.
    Bytes secSig(4, 0);
    secSig[0] = 2;
    secSig[1] = 1 | (1 << 1);
    QVERIFY(integrityOf(*driver, ubxFrame(Msg::SEC_SIG.value(), secSig)));
    const auto superseded = integrityOf(*driver, monHwFrame(3, 3));
    QVERIFY(superseded);
    QCOMPARE(superseded->jamming.state, GPSIntegrityReport::JammingState::Ok);
    QCOMPARE(superseded->antenna.state, Antenna::Short);

    // A report goes stale like the other diagnostics.
    QCOMPARE(superseded->freshAt(clock.nowUs() + 4'000'000).antenna.state, Antenna::Short);
    QCOMPARE(superseded->freshAt(clock.nowUs() + 5'000'000).antenna.state, Antenna::Unknown);
}

void outputOverflow(GPSTestClock& clock)
{
    const GPSProtocolLogCapture log;
    LoggedRuntime driver(UBX::FAMILY, makeGPSRuntimeTestIO(clock));
    const auto inf = [](UBX::MessageId message, std::string_view text) { return ubxFrame(message.value(), Bytes(text.begin(), text.end())); };
    // Configuration traffic is not navigation output.
    QVERIFY(driver->decode(inf(Msg::INF_WARNING, "txbuf alloc")).events.empty());
    driver->armNavigationDecode();
    for (const auto message : {Msg::INF_WARNING, Msg::INF_ERROR}) {
        clock.advanceBy(1000);
        const auto report = integrityOf(*driver, inf(message, "txbuf alloc"));
        QVERIFY(report);
        QCOMPARE(report->outputOverflowUs, clock.nowUs());
    }
    const uint64_t overflowUs = clock.nowUs();
    clock.advanceBy(1000);
    QVERIFY(driver->decode(inf(Msg::INF_WARNING, "other warning")).events.empty());
    // Later reports carry the latest overflow, so a consumer sees it with the next position.
    const auto later = integrityOf(*driver, monRfFrame({2}));
    QVERIFY(later);
    QCOMPARE(later->outputOverflowUs, overflowUs);
    // A repeat warns only once its interval has passed; every overflow still reaches the integrity report.
    QVERIFY(driver->decode(inf(Msg::INF_WARNING, "other warning")).events.empty());
    clock.advanceBy(static_cast<uint64_t>(std::chrono::microseconds(UBX::Protocol::REPEATED_WARNING_INTERVAL).count()));
    QVERIFY(driver->decode(inf(Msg::INF_WARNING, "other warning")).events.empty());
    QCOMPARE(log.warnings(), (QStringList{QStringLiteral("ubx msg: txbuf alloc"), QStringLiteral("ubx msg: other warning"), QStringLiteral("ubx msg: other warning")}));
}

/// The largest fixed accuracy validation accepts reaches both base configurations in 0.1 mm without overflowing.
void largestFixedAccuracy(GPSTestClock&)
{
    const GPSBaseStationConfig::Fixed largest{.position = {.latitudeDegrees = 47, .longitudeDegrees = 8, .altitudeMeters = 500}, .accuracyMeters = 429496.71875f};
    const auto items = UBX::Plan::fixedBase(largest).items;
    const auto accuracy = std::ranges::find(items, Cfg::TMODE_FIXED_POS_ACC.id, &UBX::Plan::ValsetItem::key);
    QVERIFY(accuracy != items.end());
    QCOMPARE(accuracy->value, 4294967187u);
    QCOMPARE(UBX::Plan::legacyFixedBase(largest).fixedPosAcc, 4294967187u);
}

/// Coordinates beyond their range decode as unknown.
void outOfRangeCoordinates(GPSTestClock& clock)
{
    LoggedRuntime driver(UBX::FAMILY, makeGPSRuntimeTestIO(clock));
    driver->armNavigationDecode();
    Bytes pvt(UBX::WIRE_SIZE<UBX::NavPvt>, 0);
    pvt[20] = 3;
    pvt[21] = FIX_OK;
    uint32_t tow = 0;
    /// The single position the epoch decodes to, if it decodes to exactly one event.
    const auto decodePvt = [&](int32_t longitude, int32_t latitude) -> std::optional<GPSNavigationValues> {
        (void) LittleEndian::write<int32_t>(pvt, 24, longitude);
        (void) LittleEndian::write<int32_t>(pvt, 28, latitude);
        const auto decoded = driver->decode(ubxNavigationEpoch(pvt, tow += 1000));
        if (decoded.events.size() != 1) {
            return std::nullopt;
        }
        return std::get<GPSDecodedPosition>(decoded.events.front()).navigation;
    };
    const auto limits = decodePvt(-1800000000, 900000000);
    QVERIFY(limits);
    QVERIFY(limits->latitudeDegrees == 90 && limits->longitudeDegrees == -180);
    const auto latitude = decodePvt(80000000, 900000001);
    QVERIFY(latitude);
    QVERIFY(std::isnan(latitude->latitudeDegrees) && latitude->longitudeDegrees == 8);
    const auto longitude = decodePvt(-1800000001, 470000000);
    QVERIFY(longitude);
    QVERIFY(longitude->latitudeDegrees == 47 && std::isnan(longitude->longitudeDegrees));
    const auto extremes = decodePvt((std::numeric_limits<int32_t>::max)(), (std::numeric_limits<int32_t>::min)());
    QVERIFY(extremes);
    QVERIFY(std::isnan(extremes->latitudeDegrees) && std::isnan(extremes->longitudeDegrees));
}

void navigationFixFlags(GPSTestClock& clock)
{
    using Fix = GPSPositionReport::FixType;
    constexpr std::array<Fix, 8> FIX_3D{Fix::Fix3D, Fix::Differential, Fix::RTKFloat, Fix::RTKFloat, Fix::RTKFixed, Fix::RTKFixed, Fix::Fix3D, Fix::Differential};
    // A time-only fix (5) is the held position of a base station in time mode.
    constexpr std::array<Fix, 6> UNCORRECTED{Fix::NoFix, Fix::Extrapolated, Fix::Fix2D, Fix::Fix3D, Fix::Fix3D, Fix::Static};
    for (const unsigned rawFix : {0U, 1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U, 255U}) {
        for (unsigned flags = 0; flags <= UINT8_MAX; ++flags) {
            Fix expected = rawFix < UNCORRECTED.size() ? UNCORRECTED[rawFix] : Fix::Unknown;
            if (!(flags & 1)) {
                expected = Fix::NoFix;
            } else if (rawFix == 3 || rawFix == 4) {
                expected = FIX_3D[((flags >> 6) * 2) + ((flags >> 1) & 1)];
            }
            clock.reset(GPSTestClock::START_US);
            LoggedRuntime runtime(UBX::FAMILY, makeGPSRuntimeTestIO(clock));
            auto& driver = *runtime;
            driver.armNavigationDecode();
            Bytes pvt(92);
            (void) LittleEndian::write<uint32_t>(pvt, 0, 1000);
            pvt[20] = static_cast<uint8_t>(rawFix);
            pvt[21] = static_cast<uint8_t>(flags);
            (void) LittleEndian::write<int32_t>(pvt, 24, 80000000);
            (void) LittleEndian::write<int32_t>(pvt, 28, 470000000);
            (void) LittleEndian::write<int32_t>(pvt, 56, -1500);
            (void) LittleEndian::write<int32_t>(pvt, 60, 12000);
            (void) LittleEndian::write<uint32_t>(pvt, 72, 4500000);
            QVERIFY(driver.decode(ubxFrame(Msg::NAV_PVT.value(), pvt)).events.empty());
            Bytes end(4);
            (void) LittleEndian::write<uint32_t>(end, 0, 1000);
            const auto decoded = driver.decode(ubxFrame(Msg::NAV_EOE.value(), end));
            QCOMPARE(decoded.events.size(), 1);
            const auto& fix = std::get<GPSDecodedPosition>(decoded.events.front());
            QCOMPARE(fix.navigation.fixType, expected);
            QCOMPARE(fix.velocityValid, (expected != Fix::NoFix && expected != Fix::Unknown));
            QVERIFY(fix.navigation.latitudeDegrees == 47 && fix.navigation.longitudeDegrees == 8);
            QVERIFY(std::abs(fix.navigation.speedMetersPerSecond - 12) < 1e-5f);
            QVERIFY(std::abs(fix.navigation.velocityDownMetersPerSecond + 1.5f) < 1e-5f);
            QVERIFY(std::abs(fix.navigation.courseAccuracyRadians - (std::numbers::pi_v<float> / 4)) < 1e-5f);
        }
    }
}

void largeSatelliteView(GPSTestClock& clock)
{
    UBXReceiver receiver(clock);
    GPSProtocolRuntime driver(UBX::FAMILY, ubxLink(receiver));
    unsigned baud = 115200;
    QVERIFY(driver.configure({.base = surveyInBase(1, 60s)}, baud));

    // Only the last two blocks have the used flag. Both lie beyond the chart's detail limit.
    constexpr uint8_t COUNT = 130;
    Bytes payload{0, 0, 0, 0, 1, COUNT, 0, 0};
    constexpr uint8_t SYSTEMS[] = {0, 2, 3, 6, 1};
    for (int i = 0; i < COUNT; ++i) {
        const uint8_t flags = i < COUNT - 2 ? 0 : 0x08;
        payload.insert(payload.end(), {SYSTEMS[i / 32], static_cast<uint8_t>(i % 32 + 1), 34, 40, 0, 0, 0, 0, flags, 0, 0, 0});
    }
    const auto decoded = driver.decode(ubxFrame(Msg::NAV_SAT.value(), payload));
    QCOMPARE(decoded.events.size(), 1);
    GPSDecodedData::SatelliteCounts counts;
    const auto report = counts.update(std::get<GPSDecodedSatellites>(decoded.events.front()), clock.nowUs());
    QCOMPARE(report.inView, std::optional<int>{COUNT});
    QCOMPARE(report.used, std::optional<int>{2});
    QCOMPARE(report.constellations.size(), std::size(SYSTEMS));
    QCOMPARE(report.satellites.size(), COUNT);
    QCOMPARE(std::ranges::count_if(report.satellites, &GPSSatellite::used), 2);
}

void transactionalFrames(GPSTestClock& clock)
{
    const GPSProtocolLogCapture log;
    UBXReceiver receiver(clock);
    GPSProtocolRuntime driver(UBX::FAMILY, ubxLink(receiver));
    unsigned baud = 115200;
    QVERIFY(driver.configure({.base = surveyInBase(1, 60s)}, baud));
    Bytes payload(20, 0);
    payload[4] = 1;
    payload[5] = 1;
    payload[8] = 0;
    payload[9] = 17;
    payload[10] = 35;
    const auto valid = ubxFrame(Msg::NAV_SAT.value(), payload);
    payload[9] = 23;
    auto corrupt = ubxFrame(Msg::NAV_SAT.value(), payload);
    corrupt.back() ^= 1;
    Bytes joined = valid;
    joined.insert(joined.end(), corrupt.begin(), corrupt.end());
    auto decoded = driver.decode(joined);
    QCOMPARE(decoded.events.size(), 1);
    QCOMPARE(std::get<GPSDecodedSatellites>(decoded.events[0]).constellations[0].inView, 1);
    QVERIFY(driver.decode(std::span(valid).first(valid.size() - 1)).events.empty());
    QCOMPARE(driver.decode(std::span(valid).last(1)).events.size(), 1);
    payload[5] = 2;  // A valid checksum cannot make an incomplete counted payload valid.
    QVERIFY(driver.decode(ubxFrame(Msg::NAV_SAT.value(), payload)).events.empty());
    QVERIFY(driver.decode(ubxFrame(Msg::NAV_SAT.value(), Bytes(7, 0))).events.empty());
    const auto empty = driver.decode(ubxFrame(Msg::NAV_SAT.value(), Bytes{0, 0, 0, 0, 1, 0, 0, 0}));
    QCOMPARE(empty.events.size(), 1);
    QCOMPARE(std::get<GPSDecodedSatellites>(empty.events.front()).constellations[0].inView, 0);
    // NAV-SVINFO uses one identifier space for every constellation, including two disjoint BeiDou ranges.
    Bytes legacy(8, 0);
    legacy[4] = 3;
    for (const uint8_t id : {159, 33, 65}) {
        legacy.insert(legacy.end(), {0, id, 1, 0, 42, 30, 0x0e, 0x01, 0, 0, 0, 0});
    }
    const auto channels = driver.decode(ubxFrame(Msg::NAV_SVINFO.value(), legacy));
    QCOMPARE(channels.events.size(), 1);
    const auto& systems = std::get<GPSDecodedSatellites>(channels.events.front()).constellations;
    QCOMPARE(systems.size(), 2);
    QCOMPARE(systems[0].constellation, GPSConstellation::BeiDou);
    QCOMPARE(systems[0].satellites.size(), 2);
    QCOMPARE(systems[0].satellites[0].id, 1);
    QCOMPARE(systems[0].satellites[1].id, 6);
    QCOMPARE(systems[1].constellation, GPSConstellation::GLONASS);
    QCOMPARE(systems[1].satellites.size(), 1);
    QCOMPARE(systems[1].satellites.first(), (GPSSatellite{GPSConstellation::GLONASS, 1, 270, 30, true, 42, GPSSatellite::Use::Used}));

    const QString originalIdentity = driver.identity();
    Bytes version(70, 0);
    const std::string module = "MOD=NEO-M9N";
    std::copy(module.begin(), module.end(), version.begin() + 40);
    auto badVersion = ubxFrame(Msg::MON_VER.value(), version);
    badVersion.back() ^= 1;
    QVERIFY(driver.decode(badVersion).events.empty());
    QCOMPARE(driver.identity(), originalIdentity);

    // A version without a module names only the firmware.
    Bytes baseVersion(40, 0);
    const std::string firmware = "SPG 4.04";
    std::copy(firmware.begin(), firmware.end(), baseVersion.begin());
    QVERIFY(driver.decode(ubxFrame(Msg::MON_VER.value(), baseVersion)).events.empty());
    QCOMPARE(driver.identity(), QString::fromStdString(firmware));

    Bytes pvt(UBX::WIRE_SIZE<UBX::NavPvt>, 0);
    pvt[20] = 3;
    pvt[21] = 1;
    driver.armNavigationDecode();
    Bytes epochs;
    for (uint8_t index = 1; index <= 20; ++index) {
        pvt[23] = index;
        const auto frames = ubxNavigationEpoch(pvt, index * 1000u);
        epochs.insert(epochs.end(), frames.begin(), frames.end());
    }
    unsigned count = 0;
    for (const auto& event : driver.decode(epochs).events) {
        QCOMPARE(std::get<GPSDecodedPosition>(event).navigation.satellitesUsed, ++count);
    }
    QCOMPARE(count, 20);
    driver.armNavigationDecode({.corrections = true});
    const Bytes correction = rtcmPacket(std::array<uint8_t, 2>{0x3e, 0xd0});
    std::copy(correction.begin(), correction.end(), pvt.begin() + 40);
    const auto embedded = driver.decode(ubxNavigationEpoch(pvt, 21000));
    QCOMPARE(embedded.events.size(), 1);
    QVERIFY(std::holds_alternative<GPSDecodedPosition>(embedded.events.front()));
    const auto standalone = driver.decode(correction);
    QCOMPARE(standalone.events.size(), 1);
    QVERIFY(std::holds_alternative<GPSRTCMFrame>(standalone.events.front()));
}

void controlDeadline(GPSTestClock& clock)
{
    const GPSProtocolLogCapture log;
    UBXReceiver receiver(clock);
    clock.reset(GPSTestClock::START_US);
    auto io = ubxLink(receiver);
    const auto read = io.read;
    const auto write = io.write;
    bool expireRead = false;
    bool verifyWrite = false;
    bool expiredWrite = false;
    int lateWrites = 0;
    io.read = [&](auto bytes, GPSDeadline deadline) {
        const auto result = read(bytes, deadline);
        if (expireRead && result.status == GPSReadStatus::Data) {
            clock.advanceTo(deadline.untilUs);
            expireRead = false;
            verifyWrite = true;
        }
        return result;
    };
    io.write = [&](auto bytes, GPSDeadline deadline) {
        lateWrites += verifyWrite;
        expiredWrite |= verifyWrite && deadline.remaining(clock.nowUs()) == 0ms;
        return write(bytes, deadline);
    };
    GPSProtocolRuntime driver(UBX::FAMILY, std::move(io), receiver.observer());
    unsigned baud = 115200;
    QVERIFY(driver.configure({.base = surveyInBase(1, 60s)}, baud));
    driver.receive(10ms);  // Drain the configuration responses before the unexpected message.
    receiver.model.readChunk = GPSCommandChannel::READ_CHUNK_SIZE;
    receiver.model.queueFrame(Msg::RXM_RAWX.value(), Bytes(16, 0));
    expireRead = true;
    driver.receive(10ms);
    QVERIFY(verifyWrite);
    // The command disabling it, after the expired read, gets a deadline of its own.
    QVERIFY(!expiredWrite);
    QCOMPARE(lateWrites, 1);
    QVERIFY(!failed(driver));
}

void identificationWriteBudget(GPSTestClock& clock)
{
    clock.reset(GPSTestClock::START_US);
    std::vector<uint64_t> writeDeadlines;
    std::vector<GPSConfigurationEvidence> completions;
    uint64_t replyDeadline = 0;
    auto io = makeGPSRuntimeTestIO(clock);
    io.read = [&](std::span<uint8_t>, GPSDeadline deadline) {
        if (!writeDeadlines.empty()) {
            replyDeadline = deadline.untilUs;
        }
        clock.advanceTo(deadline.untilUs);
        return GPSReadResult{GPSReadStatus::TimedOut};
    };
    io.write = [&](std::span<const uint8_t> bytes, GPSDeadline deadline) {
        writeDeadlines.push_back(deadline.untilUs);
        clock.advanceBy(40000);
        return GPSWriteResult{GPSWriteStatus::Completed, int(bytes.size()), int(bytes.size())};
    };
    GPSRuntimeObserver observer;
    observer.commandFinished = [&](const GPSConfigurationEvidence& result) { completions.push_back(result); };
    GPSProtocolRuntime driver(UBX::FAMILY, std::move(io), std::move(observer));
    unsigned baud = 115200;
    QVERIFY(!driver.configure({.base = surveyInBase(1, 60s)}, baud));
    QCOMPARE(completions.size(), 2);
    const auto& evidence = completions.front();
    QCOMPARE(evidence.command, UBX::messageName(Msg::MON_VER));
    QCOMPARE(evidence.startedAtUs, 1020000);
    // Both writes keep the shorter configuration cap and share the original identity deadline.
    QCOMPARE(completions.back().startedAtUs, evidence.startedAtUs + 1500000);
    QCOMPARE(writeDeadlines, (std::vector<uint64_t>{evidence.startedAtUs + 250000, completions.back().startedAtUs + 250000}));
    for (const auto& command : completions) {
        QCOMPARE(command.command, UBX::messageName(Msg::MON_VER));
        QVERIFY(command.acceptedBytes == 8 && command.writtenBytes == 8);
        QCOMPARE(command.outcome, GPSCommandOutcome::TimedOut);
    }
    QCOMPARE(replyDeadline, evidence.startedAtUs + 2000000);
}

void identificationRetry(GPSTestClock& clock)
{
    const QByteArray poll = ubxBytes(Msg::MON_VER.value(), {});
    {
        Fixture f(clock);
        f.receiver.model.retainSurvey(600, 60, 12500);
        f.receiver.faults.rules.push_back(reply(startsWith(poll), {}, 1, 1));
        QVERIFY(!f.configure());
        QCOMPARE(f.driver.error(), GPSProtocolError::ConsentRequired);
        QVERIFY(f.evidence().size() >= 3);
        QCOMPARE(f.evidence()[0].outcome, GPSCommandOutcome::TimedOut);
        QCOMPARE(f.evidence()[1].outcome, GPSCommandOutcome::Acknowledged);
        QCOMPARE(f.evidence()[1].command, UBX::messageName(Msg::MON_VER));
        QCOMPARE(f.receiver.model.surveyProbes, 1u);
        QCOMPARE(f.receiver.model.configurationWrites, 0);
    }
    {
        Fixture f(clock);
        f.receiver.faults.rules.push_back(silence(poll));
        const auto start = clock.nowUs();
        QVERIFY(!f.driver.probe(800ms));
        QCOMPARE(f.evidence().size(), 1);
        QCOMPARE(f.evidence().front().outcome, GPSCommandOutcome::TimedOut);
        QCOMPARE_LE(clock.nowUs() - start, 800001u);
    }
    {
        Fixture f(clock);
        f.receiver.faults.rules.push_back(reply(startsWith(poll), ubxBytes(Msg::ACK_NAK.value(), {0x0a, 0x04})));
        QVERIFY(!f.driver.probe(5s));
        QCOMPARE(f.evidence().size(), 1);
        QCOMPARE(f.evidence().front().outcome, GPSCommandOutcome::Rejected);
    }
    {
        Fixture f(clock);
        f.receiver.faults.rules.push_back(writeFails(poll, [](const QByteArray&) { return GPSWriteResult{GPSWriteStatus::TimedOut}; }));
        QVERIFY(!f.driver.probe(5s));
        QCOMPARE(f.evidence().size(), 1);
        QCOMPARE(f.evidence().front().acceptedBytes, 0);
    }
}

void reentrantPayload(GPSTestClock& clock)
{
    const GPSProtocolLogCapture log;
    UBXReceiver receiver(clock);
    GPSProtocolRuntime driver(UBX::FAMILY, ubxLink(receiver));
    bool reentered = false;
    const Bytes correction = rtcmPacket(std::array<uint8_t, 2>{0x3e, 0xd0});
    // A message handler that decodes more input while the decoder logs reuses the storage of the frame being
    // decoded; the nested frame does not log, because Qt does not pass nested messages to handlers.
    const WarningHook hook([&](const QString& message) {
        if (!reentered && message == u"ubx msg: txbuf alloc") {
            reentered = true;
            driver.armNavigationDecode({.corrections = true});
            (void) driver.consume(ubxFrame(Msg::INF_NOTICE.value(), Bytes{'o', 'k'}));
            (void) driver.consume(std::span(correction).first(4));
        }
    });
    driver.armNavigationDecode({.corrections = true});
    const std::string warning = "txbuf alloc";
    // The overflow is reported after logging, so the nested decode does not take it.
    const auto overflow = driver.decode(ubxFrame(Msg::INF_WARNING.value(), Bytes(warning.begin(), warning.end())));
    QCOMPARE(overflow.events.size(), 1);
    QCOMPARE_NE(std::get<GPSIntegrityReport>(overflow.events.front()).outputOverflowUs, 0);
    QVERIFY(reentered);
    QCOMPARE(log.warnings(), QStringList{"ubx msg: txbuf alloc"});
    const auto decoded = driver.decode(std::span(correction).subspan(4));
    QCOMPARE(decoded.events.size(), 1);
    QVERIFY(std::holds_alternative<GPSRTCMFrame>(decoded.events.front()));
    // The transmit-buffer warning sends nothing to the receiver.
    driver.receive(1ms);
    QCOMPARE(receiver.model.transportOperations, 0);
}

void isolatedFrameAndControl(GPSTestClock& clock)
{
    UBX::FrameDecoder decoder;
    const Bytes payload = {0x06, 0x24};
    const auto bytes = ubxFrame(Msg::ACK_ACK.value(), payload);
    std::array<uint8_t, 10> encoded{};
    QVERIFY(std::ranges::equal(UBX::encodeFrame(Msg::ACK_ACK, payload, encoded), bytes));
    QVERIFY(UBX::encodeFrame(Msg::ACK_ACK, payload, std::span(encoded).first(9)).empty());
    std::optional<UBX::Frame> frame;
    for (size_t index = 0; index < bytes.size(); ++index) {
        frame = decoder.consume(bytes[index]);
        QCOMPARE(frame.has_value(), (index + 1 == bytes.size()));
    }
    QCOMPARE(frame->message, Msg::ACK_ACK.value());
    QVERIFY(std::ranges::equal(frame->bytes, bytes) && std::ranges::equal(frame->payload, payload));
    auto corrupt = bytes;
    corrupt.back() ^= 1;
    for (auto byte : corrupt) {
        QVERIFY(!decoder.consume(byte));
    }
    QVERIFY(decoder.idle());
    const auto longFrame = ubxFrame(Msg::INF_NOTICE.value(), Bytes(4096, 0xa5));
    for (auto byte : longFrame) {
        frame = decoder.consume(byte);
    }
    QVERIFY(frame && frame->payload.size() == 4096 && frame->payload.back() == 0xa5);
    QVERIFY(std::ranges::equal(frame->bytes, longFrame));
    for (auto byte : std::span(bytes).first(5)) {
        QVERIFY(!decoder.consume(byte));
    }
    decoder.reset();
    for (auto byte : bytes) {
        frame = decoder.consume(byte);
    }
    QVERIFY(frame && frame->message == Msg::ACK_ACK.value() && std::ranges::equal(frame->payload, payload));

    Bytes pvt(UBX::WIRE_SIZE<UBX::NavPvt>, 0);
    pvt[20] = 3;
    pvt[21] = FIX_OK;
    const auto validUbx = ubxNavigationEpoch(pvt, 1000);
    const auto validRtcm = rtcmPacket(std::array<uint8_t, 2>{0x3e, 0xd0});
    // A frame longer than the decoder keeps is read to its end and dropped, so the frame after it decodes even when
    // the long payload holds a sync pair whose length reaches into that frame.
    Bytes oversized(UBX::MAX_PAYLOAD_SIZE + 200, 0x5a);
    const Bytes falseHeader{0xb5, 0x62, 0x01, 0x07, 0x40, 0x00};
    std::ranges::copy(falseHeader, oversized.end() - 40);
    Bytes stream = ubxFrame(Msg::INF_NOTICE.value(), oversized);
    stream.insert(stream.end(), validUbx.begin(), validUbx.end());
    stream.insert(stream.end(), validRtcm.begin(), validRtcm.end());
    LoggedRuntime receiver(UBX::FAMILY, makeGPSRuntimeTestIO(clock));
    receiver->armNavigationDecode({.corrections = true});
    const auto recovered = receiver->decode(stream);
    QCOMPARE(recovered.events.size(), 2);
    QVERIFY(std::holds_alternative<GPSDecodedPosition>(recovered.events[0]));
    QVERIFY(std::holds_alternative<GPSRTCMFrame>(recovered.events[1]));
    QVERIFY(!failed(*receiver));

    for (size_t prefix = 1; prefix <= 4; ++prefix) {
        decoder.reset();
        for (size_t i = 0; i < prefix; ++i) {
            QVERIFY(!decoder.consume(0xb5));
        }
        unsigned completed = 0;
        for (auto byte : bytes) {
            if (const auto overlapping = decoder.consume(byte)) {
                ++completed;
                QCOMPARE(overlapping->message, Msg::ACK_ACK.value());
                QVERIFY(std::ranges::equal(overlapping->payload, payload));
            }
        }
        QCOMPARE(completed, 1);
        QVERIFY(decoder.idle());
    }

    UBX::ReceiverController controller;
    controller.beginAcknowledgement(Msg::CFG_NAV5.value());
    controller.accept(UBX::Acknowledgement{Msg::CFG_RATE.value(), true});
    QCOMPARE(controller.acknowledgement(), GPSCommandOutcome::Pending);
    controller.accept(UBX::Acknowledgement{Msg::CFG_NAV5.value(), false});
    QCOMPARE(controller.acknowledgement(), GPSCommandOutcome::Rejected);
    controller.finishAcknowledgement();
    controller.accept(UBX::Acknowledgement{Msg::CFG_NAV5.value(), true});
    QCOMPARE(controller.acknowledgement(), GPSCommandOutcome::Rejected);

    const std::array<uint32_t, 2> keys{Cfg::NAVSPG_DYNMODEL.id, Cfg::RATE_MEAS.id};
    controller.beginReadback(keys);
    UBX::ConfigurationValues values;
    values.count = 2;
    values.values[0].key = values.values[1].key = keys[0];
    controller.accept(values);
    QVERIFY(!controller.readbackReady());
    values.values[0] = {.key = keys[1], .value = 200};
    values.values[1] = {.key = keys[0], .value = 4};
    controller.accept(values);
    QVERIFY(controller.readbackReady());
    QVERIFY(controller.readback().values[0].value == 4 && controller.readback().values[1].value == 200);
    QVERIFY(!UBX::decodeConfigurationValues(Bytes{1, 0, 0, 0, 1}));
}

void lateReadbackReplies(GPSTestClock&)
{
    UBX::ReceiverController controller;
    // Two consecutive optional batches time out before the next readback starts.
    for (const uint32_t key : {Cfg::ODO_USE_ODO.id, Cfg::NAVHPG_DGNSSMODE.id}) {
        controller.beginReadback(std::array{key});
        controller.finishReadback();
    }
    const std::array pending{Cfg::SEC_JAMDET_SENSITIVITY_HI.id};
    controller.beginReadback(pending);
    UBX::ConfigurationValues values;
    values.count = 1;
    values.values[0] = {.key = Cfg::ODO_USE_ODO.id, .value = 0};
    controller.accept(values);
    controller.accept(UBX::Acknowledgement{Msg::CFG_VALGET.value(), false});
    QVERIFY(!controller.readbackRejected() && !controller.readbackReady());
    QVERIFY(!controller.readbackReplyOutstanding());
    values.values[0].key = pending.front();
    controller.accept(values);
    QVERIFY(controller.readbackReady());
    controller.finishReadback();
    QVERIFY(!controller.readbackReplyOutstanding());
}

void checkedWireCodecs(GPSTestClock&)
{
    const auto fixed = []<typename T>() {
        Bytes payload(UBX::WIRE_SIZE<T>, 0);
        QVERIFY(validPayload(T::ID.value(), payload));
        QVERIFY(!validPayload(T::ID.value(), {}));
        payload.pop_back();
        QVERIFY(!validPayload(T::ID.value(), payload));
        payload.resize(UBX::WIRE_SIZE<T> + 1);
        QVERIFY(!validPayload(T::ID.value(), payload));
    };
    fixed.operator()<UBX::NavDop>();
    fixed.operator()<UBX::NavPvt>();
    fixed.operator()<UBX::NavStatus>();
    fixed.operator()<UBX::NavSvin>();
    fixed.operator()<UBX::NavHpposllh>();
    fixed.operator()<UBX::Ack>();
    QVERIFY(validPayload(Msg::NAV_PVT.value(), Bytes(84)));

    Bytes rf(28, 0);
    rf[1] = 1;
    QVERIFY(validPayload(Msg::MON_RF.value(), rf));
    rf[1] = 2;
    QVERIFY(!validPayload(Msg::MON_RF.value(), rf));
    rf[1] = 1;
    rf[0] = 99;
    QVERIFY(!validPayload(Msg::MON_RF.value(), rf));
    QVERIFY(validPayload(Msg::SEC_SIG.value(), Bytes{2, 7, 0, 0}));
    QVERIFY(!validPayload(Msg::SEC_SIG.value(), Bytes{99, 7, 0, 0}));
    QVERIFY(!validPayload(Msg::SEC_SIG.value(), Bytes{2, 7, 0, 1}));
    QCOMPARE(Wire::decode<UBX::Ack>(Bytes{6, 0x24}).msg, Msg::CFG_NAV5.value());

    for (const auto [key, value] : std::array<UBX::ConfigurationValue, 5>{{{0x50000001, 0}, {0x10000001, 2}, {0x20000001, 256}, {0x30000001, 65536}, {0x00000001, 0}}}) {
        UBX::CheckedValsetBatch<32> batch;
        QVERIFY(batch.append(0x20000001, 1));
        const auto previousSize = batch.size;
        QVERIFY(!batch.append(key, value));
        QVERIFY(!batch.append(0x20000002, 2));
        QVERIFY(batch.size == previousSize && batch.payload().empty());
    }
    UBX::CheckedValsetBatch<28> batch;
    QVERIFY(batch.payload().empty());
    QVERIFY(batch.append(0x10000001, 1));
    QVERIFY(batch.append(0x20000002, 255));
    QVERIFY(batch.append(0x30000003, 65535));
    QVERIFY(batch.append(0x40000004, UINT32_MAX));
    QCOMPARE(batch.size, batch.bytes.size());
    auto values = batch.bytes;
    QVERIFY(!UBX::decodeConfigurationValues(values));  // VALSET headers cannot masquerade as VALGET.
    values[0] = 1;
    values[1] = 0;
    const auto decoded = UBX::decodeConfigurationValues(values);
    QVERIFY(decoded && decoded->count == 4);
    QVERIFY(decoded->values[0].value == 1 && decoded->values[1].value == 255 && decoded->values[2].value == 65535 && decoded->values[3].value == UINT32_MAX);
    for (size_t length = 1; length < values.size(); ++length) {
        if (length != 4 && length != 9 && length != 14 && length != 20) {
            QVERIFY(!UBX::decodeConfigurationValues(std::span(values).first(length)));
        }
    }
    values[8] = 2;
    QVERIFY(!UBX::decodeConfigurationValues(values));
    QVERIFY(!batch.append(0x20000005, 0));
    QVERIFY(batch.payload().empty());
    batch = {};
    QVERIFY(batch.append(0x20000005, 0));
    QVERIFY(!batch.payload().empty());
}

void optionalCommandWriteEvidence(GPSTestClock& clock)
{
    for (const auto key : {Cfg::UART1INPROT_SPARTN.id, Cfg::ODO_USE_ODO.id}) {
        for (const auto failure : {GPSWriteStatus::Error, GPSWriteStatus::Cancelled}) {
            const GPSProtocolLogCapture log;
            UBXReceiver receiver(clock);
            receiver.model.failValsetKey = key;
            receiver.model.valsetWriteFailure = failure;
            GPSProtocolRuntime driver(UBX::FAMILY, ubxLink(receiver), receiver.observer());
            unsigned baud = 115200;
            QVERIFY(!driver.configure({.base = surveyInBase(1, 60s)}, baud));
            QVERIFY(!receiver.log.commands.empty());
            const auto& result = receiver.log.commands.back();
            QCOMPARE(result.command, UBX::messageName(Msg::CFG_VALSET));
            QVERIFY(!result.required);
            QCOMPARE(result.outcome, (failure == GPSWriteStatus::Cancelled ? GPSCommandOutcome::Cancelled : GPSCommandOutcome::TransportError));
            QVERIFY(result.acceptedBytes == 9 && result.writtenBytes == 7);
        }
    }
}

/// A pre-protocol-27 base needs the station position and one constellation's observations; firmware may reject the
/// other RTCM messages.
void legacyRTCMActivation(GPSTestClock& clock)
{
    const std::vector<uint16_t> msm7{Msg::RTCM3_1077.value(), Msg::RTCM3_1087.value(), Msg::RTCM3_1097.value(), Msg::RTCM3_1127.value()};
    const std::vector<uint16_t> withoutStation{Msg::RTCM3_1005.value()};
    const std::vector<uint16_t> withoutGps{Msg::RTCM3_1077.value()};
    const std::vector<uint16_t> withoutBiases{Msg::RTCM3_1230.value()};
    const std::vector<uint16_t> withoutGalileoAndBeiDou{Msg::RTCM3_1097.value(), Msg::RTCM3_1127.value()};
    std::vector<uint16_t> withoutRTCM = msm7;
    withoutRTCM.insert(withoutRTCM.end(), {Msg::RTCM3_1005.value(), Msg::RTCM3_1230.value()});

    const struct
    {
        const std::vector<uint16_t>& unsupported;
        bool active;
        GPSCorrectionConstellations constellations = GPS_ALL_CORRECTION_CONSTELLATIONS;
    } cases[] = {
        {withoutBiases, true},
        {withoutGalileoAndBeiDou, true},
        {withoutStation, false},
        {msm7, false},
        {withoutRTCM, false},
        // Acknowledging a zero rate does not enable any observations when the only requested system is rejected.
        {withoutGps, true},
        {withoutGps, false, {}},
    };

    const QStringList rejected{QStringLiteral("Receiver rejected the RTCM station position or every observation message")};
    for (const auto& scenario : cases) {
        for (bool fixed : {true, false}) {
            Fixture f(clock);
            f.receiver.model.legacy = true;
            f.receiver.model.module = "NEO-M8P";
            f.receiver.model.unsupportedMessages = scenario.unsupported;
            if (fixed) {
                f.base = fixedBaseAt(47, 8, 500, 1);
            }
            f.base.correctionConstellations = scenario.constellations;
            if (fixed) {
                QCOMPARE(f.configure(), scenario.active);
                QCOMPARE(f.driver.receiverReady(), scenario.active);
            } else {
                QVERIFY(f.configure());
                f.log.clear();
                f.receiver.model.queueSurveyReply(SurveyReply::Valid);
                (void) f.driver.receive(100ms);
                QCOMPARE(failed(f.driver), !scenario.active);
                QCOMPARE(f.driver.error(), (scenario.active ? GPSProtocolError::None : GPSProtocolError::Protocol));
            }
            QCOMPARE(f.log.warnings(), (scenario.active ? QStringList{} : rejected));
            // Every RTCM output is requested, whichever the firmware rejects.
            const auto& evidence = f.evidence();
            const auto requested = std::count_if(evidence.begin(), evidence.end(), [](const auto& command) {
                return command.command == UBX::messageName(Msg::CFG_MSG) && command.outcome == GPSCommandOutcome::Rejected;
            });
            if (fixed) {
                QCOMPARE(static_cast<size_t>(requested), scenario.unsupported.size());
            }
            QCOMPARE(
                f.receiver.model.messageRates.contains(Msg::RTCM3_1077.value()), (std::ranges::find(scenario.unsupported, Msg::RTCM3_1077.value()) == scenario.unsupported.end()));
        }
    }
}

/// A receiver preset, as the goldens drive it, configured as a survey-in base.
struct ProfileBench
{
    explicit ProfileBench(GPSTestClock& clock, UBXReceiverModel::Receiver preset = UBXReceiverModel::Receiver::F9P)
        : receiver(clock, preset)
        , runtime(UBX::FAMILY, receiver.io(), receiver.observer())
    {}

    bool configure(GPSSurveyAction action = GPSSurveyAction::Protect)
    {
        unsigned baud = 115200;
        return runtime.configure({.base = surveyInBase(2, 180s), .surveyAction = action}, baud);
    }

    bool wroteKey(uint32_t key) const
    {
        QByteArray bytes(4, '\0');
        (void) LittleEndian::write(mutableBytesOf(bytes), 0, key);
        return std::ranges::any_of(receiver.commands(), [&](const QByteArray& write) { return write.contains(bytes); });
    }

    /// The configuration commands from the VALSET that the first readback settles.
    std::vector<GPSConfigurationEvidence> fromSettledValset() const
    {
        const auto& evidence = receiver.log.commands;
        const auto readback = std::ranges::find_if(evidence, [](const auto& command) { return command.command == "UBX-CFG-VALSET readback"; });
        if (readback == evidence.begin() || readback == evidence.end()) {
            return {};
        }
        return {std::prev(readback), evidence.end()};
    }

    const GPSProtocolLogCapture log;
    UBXReceiver receiver;
    GPSProtocolRuntime runtime;
};

/// CFG-VALSET acknowledgements do not name the batch, so an optional batch answered late is settled by readback before
/// anything else is written.
void lateOptionalValsetReply(GPSTestClock& clock)
{
    const QByteArray valset = UBX::messageName(Msg::CFG_VALSET);
    const QByteArray readback = "UBX-CFG-VALSET readback";
    {
        // A late ACK and matching values accept CFG-SEC-JAMDET, so the older interference monitor is not configured.
        ProfileBench bench(clock);
        bench.receiver.model.delayOptionalAck = true;
        QVERIFY(bench.configure());
        QVERIFY(bench.runtime.receiverReady());
        QCOMPARE(bench.receiver.model.optionalAckDelays, 1);
        const auto commands = bench.fromSettledValset();
        QVERIFY(commands.size() > 2);
        QCOMPARE(commands[0].outcome, GPSCommandOutcome::TimedOut);
        QVERIFY(commands[1].command == readback && !commands[1].required);
        QCOMPARE(commands[1].outcome, GPSCommandOutcome::ReadbackVerified);
        QVERIFY(commands[2].command == valset && commands[2].outcome == GPSCommandOutcome::Acknowledged);
        QVERIFY(!bench.wroteKey(Cfg::ITFM_ENABLE.id));
        QVERIFY(bench.log.warnings().empty());
    }
    {
        // A late NAK rejects the batch rather than the next one: firmware without CFG-SEC-JAMDET gets CFG-ITFM.
        ProfileBench bench(clock);
        bench.receiver.model.delayOptionalAck = true;
        bench.receiver.model.delayOptionalNak = true;
        QVERIFY(bench.configure());
        const auto commands = bench.fromSettledValset();
        QVERIFY(commands.size() > 2);
        QCOMPARE(commands[0].outcome, GPSCommandOutcome::TimedOut);
        QVERIFY(commands[1].command == readback && commands[1].outcome == GPSCommandOutcome::Rejected);
        QVERIFY(commands[2].command == valset && commands[2].outcome == GPSCommandOutcome::Acknowledged);
        QVERIFY(bench.wroteKey(Cfg::ITFM_ENABLE.id));
        QVERIFY(bench.log.warnings().empty());
    }
    {
        // Without a late reply or a readback the batch stays ambiguous, and nothing more is written.
        ProfileBench bench(clock);
        bench.receiver.model.delayOptionalAck = true;
        bench.receiver.model.faultReadbackKey = Cfg::SEC_JAMDET_SENSITIVITY_HI.id;
        bench.receiver.model.readbackReply = UBXReceiverModel::ReadbackReply::Timeout;
        QVERIFY(!bench.configure());
        QVERIFY(!bench.runtime.receiverReady());
        const auto commands = bench.fromSettledValset();
        QCOMPARE(commands.size(), 2);
        QVERIFY(commands[1].command == readback && commands[1].outcome == GPSCommandOutcome::TimedOut);
        QVERIFY(!bench.wroteKey(Cfg::ITFM_ENABLE.id));
        QCOMPARE(bench.log.warnings(), QStringList{QStringLiteral("CFG-SEC-JAMDET probe unanswered")});
    }
    {
        // A required batch fails on its timeout; no readback can accept it.
        ProfileBench bench(clock);
        bench.receiver.model.disableReply = UBXReceiverModel::DisableReply::Timeout;
        QVERIFY(!bench.configure());
        const auto& evidence = bench.receiver.log.commands;
        QVERIFY(evidence.back().command == valset && evidence.back().required);
        QCOMPARE(evidence.back().outcome, GPSCommandOutcome::TimedOut);
        QVERIFY(std::ranges::none_of(evidence, [&](const auto& command) { return command.command == readback; }));
    }
}

/// Setup rides out replies that take much longer than usual, as while the receiver computes a navigation update.
void slowReplies(GPSTestClock& clock)
{
    for (const auto preset : {UBXReceiverModel::Receiver::F9P, UBXReceiverModel::Receiver::M8PBase}) {
        ProfileBench bench(clock, preset);
        bench.receiver.model.replyDelay = 800ms;
        QVERIFY2(bench.configure(), qPrintable(bench.runtime.errorDetail()));
        QVERIFY(bench.runtime.receiverReady());
        QVERIFY(bench.log.warnings().empty());
    }
}

/// An ACK and a NAK of one command decoded from the same read reject it: the NAK stands, whichever came first.
void acknowledgedAndRejectedInOneRead(GPSTestClock& clock)
{
    ProfileBench bench(clock);
    bench.receiver.model.readChunk = GPSCommandChannel::READ_CHUNK_SIZE;
    const std::initializer_list<uint8_t> valset{0x06, 0x8a};
    bench.receiver.faults.rules.push_back(
        reply(startsWith(QByteArray("\xb5\x62\x06\x8a", 4)), ubxBytes(Msg::ACK_ACK.value(), valset) + ubxBytes(Msg::ACK_NAK.value(), valset), 1, 1));
    QVERIFY(!bench.configure());
    QCOMPARE(bench.runtime.error(), GPSProtocolError::Protocol);
    const auto& rejected = bench.receiver.log.commands.back();
    QCOMPARE(rejected.command, UBX::messageName(Msg::CFG_VALSET));
    QVERIFY(rejected.required);
    QCOMPARE(rejected.outcome, GPSCommandOutcome::Rejected);
}

/// A NAK of an optional batch, or of its readback, proves its keys unknown and nothing more of it to arrive, also when
/// readback stands in for a baud-change ACK lost in the UART handoff. The batch is rejected rather than ambiguous: its
/// fallback follows and later batches are written.
void rejectedOptionalBatch(GPSTestClock& clock)
{
    const QByteArray valset = UBX::messageName(Msg::CFG_VALSET);
    const QByteArray readback = "UBX-CFG-VALSET readback";

    const struct
    {
        uint32_t key;
        bool baudAckLost;
        bool batchNakLost;
    } cases[] = {
        // F9 firmware before HPG 1.50 rejects CFG-SEC-JAMDET and gets CFG-ITFM.
        {Cfg::SEC_JAMDET_SENSITIVITY_HI.id, true, false},
        {Cfg::SEC_JAMDET_SENSITIVITY_HI.id, true, true},
        {Cfg::SEC_JAMDET_SENSITIVITY_HI.id, false, true},
        // Receivers without SPARTN reject a tolerated batch.
        {Cfg::UART1INPROT_SPARTN.id, false, true},
    };

    for (const auto& scenario : cases) {
        clock.reset(GPSTestClock::START_US);
        const GPSProtocolLogCapture log;
        UBXReceiver receiver(clock);
        receiver.model.receiverBaud = 9600;
        receiver.model.protocol = "27.31";
        receiver.model.loseBaudAck = scenario.baudAckLost;
        receiver.model.unsupportedKeys = {scenario.key};
        receiver.model.loseUnsupportedNak = scenario.batchNakLost;
        GPSProtocolRuntime driver(UBX::FAMILY, ubxLink(receiver), receiver.observer());
        const auto& evidence = receiver.log.commands;
        unsigned baud = 0;
        QVERIFY(driver.configure({.base = surveyInBase(1, 60s)}, baud));
        QVERIFY(driver.receiverReady());
        QVERIFY(log.warnings().isEmpty());
        QVERIFY(!receiver.model.currentSettings.contains(scenario.key));
        QCOMPARE(receiver.model.currentSettings.contains(Cfg::ITFM_ENABLE.id), (scenario.key == Cfg::SEC_JAMDET_SENSITIVITY_HI.id));
        QCOMPARE(receiver.model.currentSettings.at(Cfg::MSGOUT_UBX_NAV_PVT.port(UBX::MsgOutPort::UART1).id), 1);
        QCOMPARE(std::ranges::count(evidence, GPSCommandOutcome::Rejected, &GPSConfigurationEvidence::outcome), 1);
        const auto rejected = std::ranges::find(evidence, GPSCommandOutcome::Rejected, &GPSConfigurationEvidence::outcome);
        QCOMPARE(rejected->command, readback);
        QCOMPARE(std::prev(rejected)->command, valset);
        QCOMPARE(std::prev(rejected)->outcome, (scenario.baudAckLost ? GPSCommandOutcome::Written : GPSCommandOutcome::TimedOut));
    }
}

void surveyWithoutFixedCheck(GPSTestClock& clock)
{
    // A base that surveys reports no check.
    Fixture survey(clock);
    QVERIFY(survey.configure());
    survey.receiver.model.queueSurveyReply(SurveyReply::Valid);
    (void) survey.driver.receive(100ms);
    QVERIFY(survey.receiver.log.latest<GPSSurveyReport>().isComplete());
    QVERIFY(!survey.receiver.log.latest<GPSSurveyReport>().fixedCheck);
}

void fixedBaseSetupFailures(GPSTestClock& clock)
{
    const auto verifyFailure = [](Fixture& f, GPSCommandOutcome expected) {
        f.base = fixedBaseAt(47, 8, 500, 1);
        f.receiver.model.timeMode = 2;
        QVERIFY(!f.configure());
        QVERIFY(!f.driver.receiverReady());
        QCOMPARE(f.receiver.model.rtcmEnables, 0U);
        QVERIFY(!f.evidence().empty());
        QCOMPARE(f.evidence().back().outcome, expected);
        QCOMPARE(f.receiver.log.count<GPSSurveyReport>(), 1);
        QVERIFY(!f.receiver.log.latest<GPSSurveyReport>().isComplete());
    };
    {
        Fixture f(clock);
        f.receiver.model.legacy = true;
        f.receiver.model.module = "NEO-M8P";
        f.receiver.model.disableReply = UBXReceiverModel::DisableReply::Nak;
        verifyFailure(f, GPSCommandOutcome::Rejected);
        QVERIFY(!f.receiver.model.gnssRestartedAt);
    }
    {
        Fixture f(clock);
        const QByteArray restart("\xb5\x62\x06\x04", 4);
        f.receiver.faults.rules.push_back(writeFails(restart, [](const QByteArray&) { return GPSWriteResult{GPSWriteStatus::Error}; }));
        verifyFailure(f, GPSCommandOutcome::TransportError);
        QCOMPARE(f.receiver.model.modes, std::vector<uint32_t>{0});
    }
    {
        Fixture f(clock);
        f.receiver.model.restartPositions = {{.position = {47, 8, 500}}};
        f.receiver.model.unsupportedKeys = {Cfg::TMODE_LAT.id};
        verifyFailure(f, GPSCommandOutcome::Rejected);
        QCOMPARE(f.receiver.model.modes, std::vector<uint32_t>({0, 2}));
        QCOMPARE(f.receiver.model.timeMode, 0U);
    }
}

void legacyTimeModePollAck(GPSTestClock& clock)
{
    // The poll and the fixed-position write share a message ID. Some receivers may ACK the poll after the data.
    for (const bool reject : {false, true}) {
        Fixture f(clock);
        f.receiver.model.legacy = true;
        f.receiver.model.module = "NEO-M8P";
        f.receiver.model.acknowledgeTimeModePoll = true;
        f.receiver.model.rejectFixedPosition = reject;
        f.base = fixedBaseAt(47, 8, 500, 1);
        QCOMPARE(f.configure(), !reject);
        QCOMPARE(f.driver.receiverReady(), !reject);
        QCOMPARE(f.receiver.model.rtcmEnables > 0, !reject);
        const auto reports = f.receiver.log.reports<GPSSurveyReport>();
        QCOMPARE(reports.size(), reject ? 1 : 2);
        QCOMPARE(reports.back().isComplete(), !reject);
    }
}

void legacyFixedReadbackFailure(GPSTestClock& clock)
{
    const auto poll = ubxBytes(Msg::CFG_TMODE3.value(), QByteArrayView{});
    const auto disabled = ubxBytes(Msg::CFG_TMODE3.value(), QByteArray(UBX::WIRE_SIZE<UBX::CfgTmode3>, '\0'));
    for (const auto outcome : {GPSCommandOutcome::Rejected, GPSCommandOutcome::TimedOut, GPSCommandOutcome::TransportError}) {
        Fixture f(clock);
        f.receiver.model.legacy = true;
        f.receiver.model.module = "NEO-M8P";
        f.base = fixedBaseAt(47, 8, 500, 1);
        // Let the disabled-mode poll and the fixed-position write succeed. Fault only the second poll.
        auto fault = reply(startsWith(poll), outcome == GPSCommandOutcome::Rejected ? disabled : QByteArray{}, 2, 2);
        if (outcome == GPSCommandOutcome::TransportError) {
            fault.write = [](const QByteArray&) { return GPSWriteResult{GPSWriteStatus::Error}; };
        }
        f.receiver.faults.rules.push_back(std::move(fault));
        QVERIFY(!f.configure());
        QVERIFY(!f.evidence().empty());
        QCOMPARE(f.evidence().back().command, QByteArray("UBX-CFG-TMODE3 fixed readback"));
        QCOMPARE(f.evidence().back().outcome, outcome);
        QVERIFY(!f.driver.receiverReady());
        QCOMPARE(f.receiver.model.rtcmEnables, 0);
        QCOMPARE(f.receiver.log.count<GPSSurveyReport>(), 1);
        QVERIFY(!f.receiver.log.latest<GPSSurveyReport>().isComplete());
    }
}

/// An M8 may acknowledge a CFG-MSG rate up to a second late, so an unanswered RTCM rate is polled, and the rates the
/// poll returns for that message confirm or reject it. After a poll that expires with a reply still to come, no more
/// rates are written, as a late reply would be taken for the next rate's: activation then needs the station position
/// and an observation message confirmed before it.
void legacyRTCMRatePolls(GPSTestClock& clock)
{
    using RateAck = UBXReceiverModel::RateAck;
    const std::vector<uint16_t> order{
        Msg::RTCM3_1005.value(), Msg::RTCM3_1077.value(), Msg::RTCM3_1087.value(), Msg::RTCM3_1230.value(), Msg::RTCM3_1097.value(), Msg::RTCM3_1127.value()};
    const uint16_t station = order[0];
    const uint16_t gps = order[1];
    const uint16_t glonass = order[2];
    const uint16_t biases = order[3];

    const struct
    {
        uint16_t message;
        RateAck ack;
        bool silentPoll;
        std::chrono::milliseconds pollAckDelay;
        std::vector<uint16_t> unsupported;
        GPSCommandOutcome poll;
        bool stops;
        bool active;
    } cases[] = {
        // The late ACK answers its own rate, so the rejection of the next rate but one is still attributed to it.
        {gps, RateAck::Late, false, 0ms, {biases}, GPSCommandOutcome::ReadbackVerified, false, true},
        // The polled rates of an ignored command are not the new ones.
        {biases, RateAck::Ignored, false, 0ms, {}, GPSCommandOutcome::Rejected, false, true},
        // One NAK before the poll expires rejects the rate, but it may be the rate's late NAK with the poll's reply
        // still to come: whether the rate's NAK was lost, or it came late and the poll's NAK after the deadline.
        {biases, RateAck::Lost, false, 0ms, {biases}, GPSCommandOutcome::Rejected, true, true},
        {biases, RateAck::Late, false, 1100ms, {biases}, GPSCommandOutcome::Rejected, true, true},
        // The polled rates confirm the rate, but the poll's ACK comes after the deadline.
        {gps, RateAck::Lost, false, 1100ms, {biases}, GPSCommandOutcome::ReadbackVerified, true, true},
        // After a silent poll, the station position and GPS observations suffice; less does not.
        {glonass, RateAck::Lost, true, 0ms, {}, GPSCommandOutcome::TimedOut, true, true},
        {gps, RateAck::Lost, true, 0ms, {}, GPSCommandOutcome::TimedOut, true, false},
        {station, RateAck::Lost, true, 0ms, {}, GPSCommandOutcome::TimedOut, true, false},
    };

    const QByteArray rate = UBX::messageName(Msg::CFG_MSG);
    const QStringList unanswered{QStringLiteral("Receiver did not answer a CFG-MSG rate or its poll; later RTCM messages are not configured")};
    for (const auto& scenario : cases) {
        Fixture f(clock);
        f.receiver.model.legacy = true;
        f.receiver.model.module = "NEO-M8P";
        f.receiver.model.rateAckMessage = scenario.message;
        f.receiver.model.rateAck = scenario.ack;
        f.receiver.model.silentRatePoll = scenario.silentPoll;
        f.receiver.model.ratePollAckDelay = scenario.pollAckDelay;
        f.receiver.model.unsupportedMessages = scenario.unsupported;
        f.base = fixedBaseAt(47, 8, 500, 1);
        QCOMPARE(f.configure(), scenario.active);
        QCOMPARE(f.receiver.model.ratePolls, 1);
        QCOMPARE(f.log.warnings(), (scenario.stops ? unanswered : QStringList{}));
        const auto& evidence = f.evidence();
        const auto poll = std::ranges::find(
            evidence, "UBX-CFG-MSG " + UBX::messageName({uint8_t(scenario.message), uint8_t(scenario.message >> 8)}) + " readback", &GPSConfigurationEvidence::command);
        QVERIFY(poll != evidence.end() && poll->outcome == scenario.poll);
        QVERIFY(std::prev(poll)->command == rate && std::prev(poll)->outcome == GPSCommandOutcome::TimedOut);
        std::vector<GPSCommandOutcome> expected;
        if (!scenario.stops) {
            for (auto next = std::ranges::find(order, scenario.message) + 1; next != order.end(); ++next) {
                expected.push_back(std::ranges::find(scenario.unsupported, *next) == scenario.unsupported.end() ? GPSCommandOutcome::Acknowledged : GPSCommandOutcome::Rejected);
            }
        }
        std::vector<GPSCommandOutcome> later;
        for (auto command = std::next(poll); command != evidence.end(); ++command) {
            if (command->command == rate) {
                later.push_back(command->outcome);
            }
        }
        QCOMPARE(later, expected);
        QCOMPARE(f.receiver.model.messageRates.at(order.back()), (scenario.stops ? 0 : 1));
    }
}

/// A slow M8 answers each command up to a second late, so RTCM activation after survey-in does not fit one streaming
/// service. Activation waits for the base rate's ACK, sends a rate only with time left for its poll, and resumes in the
/// next service: the session and the finished survey survive, and every RTCM message is configured.
void slowLegacyRTCMActivation(GPSTestClock& clock)
{
    for (const auto delay : {700ms, 950ms}) {
        Fixture f(clock);
        f.receiver.model.legacy = true;
        f.receiver.model.module = "NEO-M8P";
        QVERIFY(f.configure());
        const auto modes = f.receiver.model.modes;
        const auto activated = [&f] { return f.receiver.model.messageRates.at(Msg::RTCM3_1127.value()) != 0; };
        f.receiver.model.replyDelay = delay;
        f.receiver.model.queueSurveyReply(SurveyReply::Valid);
        const uint64_t started = clock.nowUs();
        (void) f.driver.receive(100ms);
        // The first service stops within its budget and leaves the rest to the next service.
        QVERIFY(clock.nowUs() - started < static_cast<uint64_t>(std::chrono::microseconds(100ms + GPSCommandChannel::SERVICE_TIMEOUT).count()));
        QVERIFY(!activated());
        for (int service = 0; service < 4 && !activated(); ++service) {
            (void) f.driver.receive(100ms);
        }
        QVERIFY(activated());
        // The finished activation sends nothing more.
        const unsigned writes = f.receiver.model.configurationWrites;
        (void) f.driver.receive(100ms);
        QCOMPARE(f.receiver.model.configurationWrites, writes);
        QVERIFY(!failed(f.driver));
        QCOMPARE(f.receiver.model.modes, modes);
        for (const auto& output : UBX::Plan::legacyRTCMOutput({})) {
            QCOMPARE(f.receiver.model.messageRates.at(output.rate.message.value()), output.rate.rate);
        }
        QVERIFY(f.log.warnings().isEmpty());
    }
}

void stalledLegacyRTCMActivation(GPSTestClock& clock)
{
    for (const bool answersBaseRate : {false, true}) {
        Fixture f(clock);
        f.receiver.model.legacy = true;
        f.receiver.model.module = "NEO-M8P";
        QVERIFY(f.configure());
        if (!answersBaseRate) {
            f.receiver.faults.rules.push_back(silence(QByteArray("\xb5\x62\x06\x08", 4)));  // CFG-RATE
        }
        f.receiver.faults.rules.push_back(silence(QByteArray("\xb5\x62\x06\x01", 4)));      // CFG-MSG
        f.receiver.model.queueSurveyReply(SurveyReply::Valid);
        // Navigation still arrives, so the worker's idle timeout cannot end this session.
        for (unsigned attempt = 0; attempt < UBX::Plan::LEGACY_RTCM_STALL_LIMIT; ++attempt) {
            QVERIFY(!failed(f.driver));
            f.receiver.model.queueBytes(ubxNavigationEpoch(ubxFix3D(), 1000 + 200 * attempt));
            QVERIFY(positionUpdated(f.driver.receive(100ms)));
        }
        QCOMPARE(f.driver.error(), GPSProtocolError::Protocol);
        QCOMPARE(f.driver.errorDetail(), QStringLiteral("u-blox receiver did not start RTCM output after the survey-in"));
        QCOMPARE(f.receiver.model.rtcmEnables, 0);
    }
}

void intermittentLegacyRTCMActivation(GPSTestClock& clock)
{
    Fixture f(clock);
    f.receiver.model.legacy = true;
    f.receiver.model.module = "NEO-M8P";
    QVERIFY(f.configure());
    f.receiver.model.queueSurveyReply(SurveyReply::Valid);
    const auto stall = [&] {
        f.receiver.faults.rules.push_back(silence(QByteArray("\xb5\x62\x06\x08", 4)));
        for (unsigned i = 1; i < UBX::Plan::LEGACY_RTCM_STALL_LIMIT; ++i) {
            (void) f.driver.receive(100ms);
            QVERIFY(!failed(f.driver));
        }
        f.receiver.faults.rules.clear();
    };
    stall();
    // Settle some rates in one service, but not the entire output plan.
    f.receiver.model.replyDelay = 700ms;
    (void) f.driver.receive(100ms);
    QVERIFY(f.receiver.model.rtcmEnables > 0);
    QCOMPARE(f.receiver.model.messageRates.at(Msg::RTCM3_1127.value()), 0);
    f.receiver.model.replyDelay = 0ms;
    stall();
    (void) f.driver.receive(100ms);
    QVERIFY(!failed(f.driver));
    QCOMPARE(f.receiver.model.messageRates.at(Msg::RTCM3_1127.value()), 1);
}

/// A failed write or cancellation during the GNSS restart or stop poll must not start a survey.
void surveyStopPollFailures(GPSTestClock& clock)
{
    const QByteArray restart("\xb5\x62\x06\x04", 4);
    const QByteArray poll("\xb5\x62\x01\x3b", 4);
    for (const auto& [prefix, occurrence, command] : {
             std::tuple{poll, 1, QByteArray("UBX-NAV-SVIN before configuration")},
             std::tuple{restart, 1, QByteArray("UBX-CFG-RST GNSS hot start")},
             std::tuple{poll, 2, QByteArray("UBX-NAV-SVIN stopped")},
         }) {
        for (const bool failWrite : {true, false}) {
            clock.reset();
            ProfileBench bench(clock);
            if (failWrite) {
                bench.receiver.faults.rules.push_back(writeFails(prefix, [](const QByteArray&) { return GPSWriteResult{GPSWriteStatus::Error}; }));
            } else {
                bench.receiver.faults.rules.push_back(afterCommand(prefix, [](ScriptedReceiver& link) { link.cancel(); }));
            }
            bench.receiver.faults.rules.back().first = occurrence;
            QVERIFY(!bench.configure());
            if (prefix == poll && occurrence == 1) {
                QVERIFY(bench.receiver.model.modes.empty());
                QVERIFY(bench.receiver.model.currentSettings.empty());
            }
            QCOMPARE(bench.runtime.error(), failWrite ? GPSProtocolError::Transport : GPSProtocolError::Cancelled);
            QCOMPARE(bench.receiver.model.starts, 0u);
            if (prefix == restart) {
                QCOMPARE(bench.receiver.model.surveyPolls, 0u);
            }
            QVERIFY(!bench.receiver.log.commands.empty());
            QCOMPARE(bench.receiver.log.commands.back().command, command);
            if (failWrite) {
                QCOMPARE(bench.runtime.errorDetail(), QStringLiteral("Could not write '%1' to the u-blox receiver").arg(QString::fromLatin1(command)));
            }
        }
    }
}

/// A receiver without base support is identified and left as it is: the MON-VER poll is the only command. The
/// profile-m8n-survey golden pins the transcript.
void receiversWithoutBase(GPSTestClock& clock)
{
    using Receiver = UBXReceiverModel::Receiver;

    const struct
    {
        Receiver receiver;
        const char* identity;
        const char* error;
    } receivers[] = {
        {Receiver::M9N, "NEO-M9N SPG 4.04", "NEO-M9N cannot run as an RTK base station"},
        {Receiver::M10, "MAX-M10S SPG 5.10", "MAX-M10S cannot run as an RTK base station"},
        {Receiver::M8PRover, "NEO-M8P-0 HPG 1.40", "NEO-M8P-0 cannot run as an RTK base station"},
        {Receiver::F9R, "ZED-F9R HPS 1.30", "ZED-F9R cannot run as an RTK base station"},
        {Receiver::Unidentified, "UNKNOWN UNKNOWN", "UNKNOWN cannot run as an RTK base station"},
        {Receiver::U6, "EXT CORE", "This u-blox receiver cannot run as an RTK base station"},
        {Receiver::M8NEarly, "EXT CORE", "This u-blox receiver cannot run as an RTK base station"},
    };

    for (const auto& row : receivers) {
        clock.reset();
        ProfileBench bench(clock, row.receiver);
        QVERIFY2(!bench.configure(), row.identity);
        QCOMPARE(bench.runtime.error(), GPSProtocolError::Protocol);
        QCOMPARE(bench.runtime.identity(), QString::fromLatin1(row.identity));
        QCOMPARE(bench.runtime.errorDetail(), QString::fromLatin1(row.error));
        QCOMPARE(bench.receiver.commands().size(), 1);
        QCOMPARE(bench.receiver.log.commands.size(), 1u);
        QCOMPARE(bench.receiver.log.commands.front().outcome, GPSCommandOutcome::Acknowledged);
    }
}

void gpsL5Signal(GPSTestClock& clock)
{
    const struct
    {
        const char* module;
        const char* firmware;
        bool supportsL5;
        bool rejectsEnable;
    } cases[] = {
        {"NEO-F9P", "HPGL1L5 1.40", true, false},
        {"NEO-F9P", "HPGL1L5 1.40", true, true},
        {"ZED-X20P", "HPG 2.10", true, false},
        {"ZED-F9P", "HPG 1.13", false, false},
    };
    for (const auto& row : cases) {
        for (const bool firmwareFirst : {true, false}) {
            Fixture f(clock);
            auto& model = f.receiver.model;
            model.module = row.module;
            model.firmwareVersion = row.firmware;
            model.firmwareFirst = firmwareFirst;
            if (row.rejectsEnable) {
                model.unsupportedKeys = {Cfg::SIGNAL_GPS_L5_ENA.id};
            }
            QVERIFY2(f.configure(), row.module);
            if (row.supportsL5 && !row.rejectsEnable) {
                QVERIFY(model.currentSettings.contains(Cfg::SIGNAL_GPS_L5_ENA.id));
                QCOMPARE(model.currentSettings.at(Cfg::SIGNAL_GPS_L5_ENA.id), 1u);
            } else {
                QVERIFY(!model.currentSettings.contains(Cfg::SIGNAL_GPS_L5_ENA.id));
            }
            QCOMPARE(model.currentSettings.contains(Cfg::SIGNAL_HEALTH_L5.id), row.supportsL5);
            QCOMPARE(f.log.warnings(), row.rejectsEnable ? QStringList{QStringLiteral("GPS L5 signal not supported by this receiver")} : QStringList{});
        }
    }
}

// Recorded and synthetic fixtures with independently decoded expectations.

/// The u-blox family without a link, decoding navigation output.
struct NavigationDecoder : LoggedRuntime
{
    explicit NavigationDecoder(GPSTestClock& clock)
        : LoggedRuntime(UBX::FAMILY, makeDecoderOnlyIO(clock))
    {
        runtime.armNavigationDecode();
    }
};

std::vector<uint8_t> timed(std::vector<uint8_t> frame, uint32_t tow, size_t offset = 0)
{
    for (size_t byte = 0; byte < 4; ++byte) {
        frame[6 + offset + byte] = tow >> (8 * byte);
    }
    ubxChecksum(frame);
    return frame;
}

std::vector<uint8_t> endEpoch(uint32_t tow)
{
    return timed({0xb5, 0x62, 1, 0x61, 4, 0, 0, 0, 0, 0, 0, 0}, tow);
}

void independentIntegrity(GPSTestClock& clock)
{
    const auto integrity = fixtureBytes("synthetic-integrity.ubx");
    QVERIFY(integrity);
    const auto& integrityBytes = *integrity;
    for (const size_t chunkSize : {1u, 7u, 256u}) {
        clock.advanceBy(1000000);
        NavigationDecoder decoder(clock);
        auto& ubx = *decoder;
        for (const auto& expected : GPSFixture::integrity) {
            auto remaining = std::span(integrityBytes).subspan(expected.offset, expected.size);
            auto corrupt = std::vector<uint8_t>(remaining.begin(), remaining.end());
            QVERIFY(!corrupt.empty());
            corrupt.back() ^= 1;
            QVERIFY(ubx.decode(corrupt).events.empty());
            while (!remaining.empty()) {
                const auto count = std::min(chunkSize, remaining.size());
                const auto decoded = ubx.decode(remaining.first(count));
                remaining = remaining.subspan(count);
                if (!remaining.empty()) {
                    QVERIFY(decoded.events.empty());
                    continue;
                }
                QCOMPARE(decoded.events.size(), 1);
                const auto& actual = std::get<GPSIntegrityReport>(decoded.events.front());
                QCOMPARE(static_cast<unsigned>(actual.spoofing.state), expected.spoofing);
                QCOMPARE(static_cast<unsigned>(actual.jamming.state), expected.jamming);
                QCOMPARE(static_cast<unsigned>(actual.antenna.state), expected.antenna);
                QCOMPARE_NE(actual.spoofing.timestampUs, 0);
                QCOMPARE(actual.jamming.timestampUs != 0, expected.jamming != 0);
            }
        }
    }
}

void independentNavigation(GPSTestClock& clock)
{
    for (const auto& expected : GPSFixture::navigation) {
        const auto epoch = fixtureBytes(FixtureSlice{expected.file, expected.offset, expected.size});
        QVERIFY(epoch);
        NavigationDecoder decoder(clock);
        for (const auto byte : *epoch) {
            decoder->consume({&byte, 1});
        }
        QCOMPARE(decoder.count<GPSDecodedPosition>(), 1);
        const auto& actual = decoder.position.navigation;
        QCOMPARE(static_cast<unsigned>(actual.fixType), expected.fix);
        // The two round the receiver's nanoseconds differently.
        QVERIFY(matches(static_cast<double>(actual.utcTimeUs), static_cast<double>(expected.utc), 1.5));
        QCOMPARE(actual.satellitesUsed, expected.satellites);
        QVERIFY(matches(actual.latitudeDegrees, expected.latitude, 1e-10));
        QVERIFY(matches(actual.longitudeDegrees, expected.longitude, 1e-10));
        QVERIFY(matches(actual.altitudeMslMeters, expected.msl));
        QVERIFY(matches(actual.altitudeEllipsoidMeters, expected.ellipsoid));
        QVERIFY(matches(actual.horizontalAccuracyMeters, expected.horizontalAccuracy));
        QVERIFY(matches(actual.verticalAccuracyMeters, expected.verticalAccuracy));
        QVERIFY(matches(actual.horizontalDop, expected.hdop));
        QVERIFY(matches(actual.verticalDop, expected.vdop));
        QVERIFY(matches(actual.speedMetersPerSecond, expected.speed));
        QVERIFY(matches(actual.courseRadians, expected.course));
        QVERIFY(matches(actual.courseAccuracyRadians, expected.courseAccuracy));
        QVERIFY(matches(actual.velocityDownMetersPerSecond, expected.velocityDown));
    }
}

void invalidPosition(GPSTestClock& clock)
{
    for (const bool invalid : {false, true}) {
        NavigationDecoder decoder(clock);
        auto pvt = ubxFix3D();
        pvt[78] = invalid ? 0x01 : 0;
        decoder->consume(ubxFrame(Msg::NAV_PVT.value(), pvt));
        decoder->consume(endEpoch(0));
        QCOMPARE(decoder.count<GPSDecodedPosition>(), 1);
        QCOMPARE(std::isnan(decoder.position.navigation.latitudeDegrees), invalid);
        QCOMPARE(std::isnan(decoder.position.navigation.horizontalAccuracyMeters), invalid);
    }
}

void independentSurvey(GPSTestClock& clock)
{
    NavigationDecoder decoder(clock);
    for (const auto& expected : GPSFixture::surveys) {
        const auto status = fixtureBytes(FixtureSlice{"synthetic-survey.ubx", expected.offset, expected.size});
        QVERIFY(status);
        decoder->consume(*status);
        const auto actual = decoder.latest<GPSSurveyReport>();
        QCOMPARE(actual.duration.count(), expected.duration);
        QCOMPARE(actual.valid, expected.valid);
        QCOMPARE(actual.active, expected.active);
        QVERIFY(actual.meanAccuracyMeters && matches(*actual.meanAccuracyMeters, expected.accuracy));
        QVERIFY(matches(actual.position.latitudeDegrees, expected.latitude, 1e-10));
        QVERIFY(matches(actual.position.longitudeDegrees, expected.longitude, 1e-10));
        QVERIFY(matches(actual.position.altitudeMeters, expected.height));
    }
}

/// The time mode commands match the same settings serialized by pyubx2.
void independentBaseCommands(GPSTestClock&)
{
    namespace Plan = UBX::Plan;
    const GPSBaseStationConfig::SurveyIn survey{.accuracyMeters = GPSFixture::surveyInAccuracy, .duration = std::chrono::seconds(GPSFixture::surveyInSeconds)};
    const GPSBaseStationConfig::Fixed fixed{
        .position = {GPSFixture::fixedBaseLatitude, GPSFixture::fixedBaseLongitude, GPSFixture::fixedBaseHeight},
        .accuracyMeters = static_cast<float>(GPSFixture::fixedBaseAccuracy),
    };
    UBX::CheckedValsetBatch<Plan::VALSET_CAPACITY> valset;
    for (const auto& item : Plan::fixedBase(fixed).items) {
        QVERIFY(valset.append(item.key, item.value));
    }
    Bytes commands;
    for (const auto& frame : {ubxFrame(Msg::CFG_TMODE3.value(), Wire::encode(Plan::legacySurveyIn(survey))),
                              ubxFrame(Msg::CFG_TMODE3.value(), Wire::encode(Plan::legacyFixedBase(fixed))), ubxFrame(Msg::CFG_VALSET.value(), valset.payload())}) {
        std::ranges::copy(frame, std::back_inserter(commands));
    }
    const auto expected = fixtureBytes("synthetic-base-commands.ubx");
    QVERIFY(expected);
    QCOMPARE(toByteArray(commands).toHex(), toByteArray(*expected).toHex());
}

void navigationEpochs(GPSTestClock& clock)
{
    for (bool before : {false, true}) {
        NavigationDecoder decoder(clock);
        auto& ubx = *decoder;
        const auto observations = [&decoder] { return decoder.reports<GPSDecodedPosition>(); };
        const auto pvtFixture = fixtureBytes(NAV_PVT);
        const auto dopFixture = fixtureBytes(NAV_DOP);
        const auto hpFixture = fixtureBytes("nav-hpposllh.ubx");
        QVERIFY(pvtFixture && dopFixture && hpFixture);
        const auto pvt = timed(*pvtFixture, GPSTime::WEEK_MS - 1000);
        const auto dop = timed(*dopFixture, GPSTime::WEEK_MS - 1000);
        const auto hp = timed(*hpFixture, GPSTime::WEEK_MS - 1000, 4);
        ubx.consume(before ? dop : pvt);
        ubx.consume(hp);
        ubx.consume(before ? pvt : dop);
        QVERIFY(observations().empty());
        ubx.consume(endEpoch(GPSTime::WEEK_MS - 1000));
        QCOMPARE(observations().size(), 1);
        QVERIFY(std::abs(observations().back().navigation.latitudeDegrees - 53.337816927) < 1e-9);
        QVERIFY(std::abs(observations().back().navigation.horizontalDop - 0.58) < 1e-6);
        QCOMPARE_NE(observations().back().navigation.utcTimeUs, 0);
        ubx.consume(pvt);
        ubx.consume(endEpoch(GPSTime::WEEK_MS - 1000));
        QCOMPARE(observations().size(), 1);
        ubx.consume(timed(pvt, 0));
        clock.advanceBy(UBX::EpochAssembler::MAX_AGE);
        ubx.consume({});
        QCOMPARE(observations().size(), 2);
        QVERIFY(std::isnan(observations().back().navigation.horizontalDop));
        QVERIFY(std::abs(observations().back().navigation.latitudeDegrees - 53.4507228) < 1e-8);
        // Adjacent epochs can interleave without donating DOP to one another.
        ubx.consume(timed(pvt, 1000));
        ubx.consume(timed(dop, 2000));
        ubx.consume(timed(dop, 1000));
        ubx.consume(endEpoch(1000));
        QCOMPARE(observations().size(), 3);
        ubx.consume(timed(pvt, 2000));
        ubx.consume(endEpoch(2000));
        QCOMPARE(observations().size(), 4);
        QVERIFY(std::abs(observations().back().navigation.horizontalDop - 0.58) < 1e-6);
        // Metadata-only epochs never manufacture a position.
        ubx.consume(timed(dop, 3000));
        clock.advanceBy(UBX::EpochAssembler::MAX_AGE);
        ubx.consume({});
        QCOMPARE(observations().size(), 4);
        auto fixed = timed(pvt, 4000);
        fixed[6 + 21] = 0x81;
        ubxChecksum(fixed);
        ubx.consume(fixed);
        clock.advanceBy(UBX::EpochAssembler::MAX_AGE);
        ubx.consume({});
        QCOMPARE(observations().size(), 5);
        QCOMPARE(observations().back().navigation.fixType, GPSPositionReport::FixType::RTKFixed);
        QVERIFY(std::abs(observations().back().navigation.latitudeDegrees - 53.4507228) < 1e-8);
        // More than half a week ahead looks like an old epoch, until the previous timeline has gone silent.
        constexpr uint32_t JUMPED_TOW = 400'000'000;
        ubx.consume(timed(pvt, JUMPED_TOW));
        ubx.consume(endEpoch(JUMPED_TOW));
        QCOMPARE(observations().size(), 5);
        clock.advanceBy(UBX::EpochAssembler::TIMELINE_TIMEOUT);
        for (const uint32_t tow : {JUMPED_TOW + 1000, JUMPED_TOW + 2000}) {
            ubx.consume(timed(pvt, tow));
            ubx.consume(endEpoch(tow));
        }
        QCOMPARE(observations().size(), 7);
        // A third epoch publishes the oldest of the two in progress, whichever arrived first; one older than both is left out.
        constexpr uint32_t OLDEST_TOW = JUMPED_TOW + 3000;
        ubx.consume(timed(pvt, OLDEST_TOW + 1000));
        ubx.consume(timed(pvt, OLDEST_TOW));
        ubx.consume(timed(dop, OLDEST_TOW));
        QCOMPARE(observations().size(), 7);
        ubx.consume(timed(pvt, OLDEST_TOW + 2000));
        QCOMPARE(observations().size(), 8);
        QVERIFY(std::abs(observations().back().navigation.horizontalDop - 0.58) < 1e-6);
        ubx.consume(timed(pvt, OLDEST_TOW + 500));
        QCOMPARE(observations().size(), 8);
        ubx.consume(endEpoch(OLDEST_TOW + 2000));
        QCOMPARE(observations().size(), 10);
    }
}

void independentSequences(GPSTestClock& clock)
{
    NavigationDecoder decoder(clock);
    auto& ubx = *decoder;
    const auto& position = decoder.position;
    const auto navigation = fixtureBytes("navigation.ubx");
    QVERIFY(navigation);
    for (const auto byte : *navigation) {
        ubx.consume({&byte, 1});
    }
    const auto satellites = decoder.latest<GPSDecodedSatellites>();
    size_t satelliteCount = 0;
    constexpr GPSConstellation systems[] = {GPSConstellation::GPS,     GPSConstellation::SBAS, GPSConstellation::Galileo, GPSConstellation::BeiDou,
                                            GPSConstellation::Unknown, GPSConstellation::QZSS, GPSConstellation::GLONASS};
    for (const auto& actual : satellites.constellations) {
        QCOMPARE(actual.satellites.size(), actual.inView);
        for (const auto& satellite : actual.satellites) {
            QVERIFY(satelliteCount < std::size(GPSFixture::satellites));
            const auto& expected = GPSFixture::satellites[satelliteCount++];
            QVERIFY(expected.gnss < std::size(systems));
            QCOMPARE(actual.constellation, systems[expected.gnss]);
            QCOMPARE(satellite.constellation, actual.constellation);
            QCOMPARE(satellite.id, expected.id);
            QCOMPARE(satellite.signalDbHz, expected.signal);
            QVERIFY(satellite.directionKnown);
            QCOMPARE(satellite.elevationDegrees, expected.elevation);
            QCOMPARE(satellite.azimuthDegrees, expected.azimuth);
            QCOMPARE(satellite.use, expected.used ? GPSSatellite::Use::Used : GPSSatellite::Use::Unused);
        }
    }
    QCOMPARE(satelliteCount, std::size(GPSFixture::satellites));

    const auto mixedFixture = fixtureBytes("mixed.gps");
    QVERIFY(mixedFixture);
    const auto& mixed = *mixedFixture;
    for (const auto& expected : GPSFixture::corrections) {
        RTCMFramer frame;
        for (unsigned i = 0; i < expected.size; ++i) {
            QCOMPARE(frame.addByte(mixed[expected.offset + i]), (i + 1 == expected.size));
        }
        QVERIFY(frame.valid() && frame.messageId() == expected.id);
        QCOMPARE(frame.frame().size(), expected.size);
        std::vector<uint8_t> corrupt(frame.frame().begin(), frame.frame().end());
        QVERIFY(!corrupt.empty());
        corrupt.back() ^= 1;
        QVERIFY(!RTCMFramer::isValidFrame(std::span<const uint8_t>(corrupt)));
    }
    ubx.consume(mixed);
    clock.advanceBy(UBX::EpochAssembler::MAX_AGE);
    ubx.consume({});
    QVERIFY(std::abs(position.navigation.latitudeDegrees - 32.0658325) < 1e-8);
    const auto nmea = fixtureBytes("gga.nmea");
    QVERIFY(nmea);
    const auto sentence = NMEA::sentence({reinterpret_cast<const char*>(nmea->data()), nmea->size()});
    QVERIFY(sentence);
    const auto gga = NMEA::gga(*sentence);
    QVERIFY(gga);
    QVERIFY(std::abs(gga->latitude - GPSFixture::ggaLatitude) < 1e-8);
    QVERIFY(std::abs(gga->longitude - GPSFixture::ggaLongitude) < 1e-8);
    QVERIFY(std::abs(gga->altitude - GPSFixture::ggaAltitude) < 1e-6);
    QCOMPARE(gga->satellitesUsed, GPSFixture::ggaSatellites);
}

/// The recorded NAV-PVT and NAV-SAT, and the receiver profile and schema tables they rely on.
void recordedNavigation(GPSTestClock& clock)
{
    QVERIFY(!UBX::receiverProfile(UBX::Board::u_blox9).rtcmOutput);
    QVERIFY(UBX::receiverProfile(UBX::Board::u_blox9_F9P_L1L2).rtcmOutput);
    QCOMPARE(UBX::configurationValueBytes(0x50000001), 0);
    QCOMPARE(UBX::configurationValueBytes(0x30000001), 2);
    for (const auto& schema : UBX::MESSAGE_SCHEMAS) {
        std::vector<uint8_t> shortPayload(schema.minimum - 1);
        QVERIFY(!validPayload(schema.message, shortPayload));
        std::vector<uint8_t> longPayload(schema.maximum + 1);
        QVERIFY(!validPayload(schema.message, longPayload));
    }
    NavigationDecoder decoder(clock);
    auto& ubx = *decoder;
    const auto& position = decoder.position;
    const auto recordedPvt = fixtureBytes(NAV_PVT);
    const auto recordedSatellites = fixtureBytes(NAV_SAT);
    QVERIFY(recordedPvt && recordedSatellites);
    const auto& pvt = *recordedPvt;
    for (auto byte : pvt) {
        ubx.consume({&byte, 1});
    }
    // Without NAV-EOE, the epoch is published at its deadline.
    clock.advanceBy(UBX::EpochAssembler::MAX_AGE);
    ubx.consume({});
    QVERIFY(std::abs(position.navigation.latitudeDegrees - 53.4507228) < 1e-8);
    QVERIFY(std::abs(position.navigation.longitudeDegrees + 2.2402855) < 1e-8);
    QVERIFY(std::abs(position.navigation.altitudeMslMeters - 42.701) < 1e-6);
    QVERIFY(position.velocityValid);
    QCOMPARE(position.navigation.satellitesUsed, 26);
    ubx.consume(*recordedSatellites);
    const auto satellites = decoder.latest<GPSDecodedSatellites>();
    int satelliteCount = 0;
    for (const auto& system : satellites.constellations) {
        satelliteCount += system.inView;
    }
    QCOMPARE(satelliteCount, 43);
    const auto timestamp = position.navigation.timestampUs;
    auto corrupt = pvt;
    corrupt[30] ^= 1;
    QCOMPARE(ubx.consume(corrupt), GPSReceiveUpdates{});
    QCOMPARE(position.navigation.timestampUs, timestamp);
}

void delayedSurveyProbe(GPSTestClock& clock)
{
    for (const auto& [delay, retained, expected] : {
             std::tuple{535ms, false, GPSProtocolError::None},
             std::tuple{916ms, true, GPSProtocolError::ConsentRequired},
             std::tuple{1100ms, false, GPSProtocolError::None},
             std::tuple{1600ms, false, GPSProtocolError::Protocol},
         }) {
        Fixture f(clock);
        auto& model = f.receiver.model;
        model.module = "NEO-F9P";
        model.firmwareVersion = "HPGL1L5 1.40";
        if (retained) {
            model.retainSurvey(600, 60, 12500);
        }
        f.receiver.faults.rules.push_back(afterCommand(ubxBytes(Msg::MON_VER.value(), {}), [&](ScriptedReceiver&) { model.replyDelay = delay; }));
        f.receiver.faults.rules.push_back(afterCommand(ubxBytes(Msg::NAV_SVIN.value(), {}), [&](ScriptedReceiver&) { model.replyDelay = 0ms; }));
        QCOMPARE(f.configure(), expected == GPSProtocolError::None);
        QCOMPARE(f.driver.error(), expected);
        QCOMPARE(model.surveyProbes, 1u);
        if (expected != GPSProtocolError::None) {
            QCOMPARE(model.configurationWrites, 0);
        }
    }
}

void silentIdleZed(GPSTestClock& clock)
{
    using Readback = UBXReceiverModel::ReadbackReply;
    for (const auto& [mode, reply] : {std::pair{0u, Readback::Value}, {1u, Readback::Value}, {2u, Readback::Value}, {0u, Readback::Timeout}, {0u, Readback::WrongLayer}}) {
        Fixture f(clock);
        auto& model = f.receiver.model;
        model.protocol = "27.12";
        model.firmwareVersion = "HPG 1.13";
        model.initialSurveyReply = SurveyReply::Silent;
        model.timeMode = mode;
        model.readbackReply = reply;
        GPSSurveyInspection inspection;
        unsigned baud = 115200;
        const bool idle = mode == 0 && reply == Readback::Value;
        QCOMPARE(f.driver.configure({.inspection = &inspection}, baud), idle);
        QCOMPARE(model.configurationWrites, 0);
        QCOMPARE(model.surveyProbes, 1u);
        QVERIFY(!inspection.duration && !inspection.meanAccuracyMeters && !inspection.limits);
        QVERIFY(!f.driver.receiverReady());
        if (idle) {
            // It stays silent once the time mode is off, before the survey starts.
            model.surveyReplies = {SurveyReply::Silent};
            QVERIFY(f.configure());
            QCOMPARE(model.starts, 1);
        } else {
            QVERIFY(!f.configure());
            QCOMPARE(model.configurationWrites, 0);
        }
    }
}

void surveyPreflight(GPSTestClock& clock)
{
    for (auto reply : {SurveyReply::Valid, SurveyReply::Active, SurveyReply::Silent, SurveyReply::BadChecksum, SurveyReply::BadLength}) {
        ProfileBench bench(clock);
        bench.receiver.model.initialSurveyReply = reply;
        const bool retained = reply == SurveyReply::Valid || reply == SurveyReply::Active;
        // Even permission to restart is insufficient when there is no usable status.
        QVERIFY(!bench.configure(retained ? GPSSurveyAction::Protect : GPSSurveyAction::Replace));
        QCOMPARE(bench.runtime.error(), retained ? GPSProtocolError::ConsentRequired : GPSProtocolError::Protocol);
        QCOMPARE(bench.receiver.model.surveyProbes, 1u);
        QCOMPARE(bench.receiver.commands().size(), retained ? 3 : 2);
        QCOMPARE(bench.receiver.model.configurationWrites, 0);
        QCOMPARE(bench.receiver.log.count<GPSSurveyReport>(), 0);
        QVERIFY(!bench.runtime.receiverReady());
    }
}

void continueSurvey(GPSTestClock& clock)
{
    using Receiver = UBXReceiverModel::Receiver;
    for (auto preset : {Receiver::F9P, Receiver::M8PBase}) {
        for (bool completed : {false, true}) {
            ProfileBench bench(clock, preset);
            auto& model = bench.receiver.model;
            model.retainSurvey(329000, 180, 20000, completed);
            QVERIFY(bench.configure(GPSSurveyAction::Continue));
            QVERIFY(bench.runtime.receiverReady());
            QCOMPARE(bench.receiver.log.count<GPSSurveyReport>(), 1);
            const auto& status = bench.receiver.log.latest<GPSSurveyReport>();
            QCOMPARE(status.active, !completed);
            QCOMPARE(status.isComplete(), completed);
            if (!completed) {
                QCOMPARE(status.duration, 329000s);
                QCOMPARE(model.rtcmEnables, 0);
                model.queueSurveyReply(SurveyReply::Valid);
            }
            (void) bench.runtime.receive(100ms);
            QVERIFY(model.rtcmEnables > 0);
            QVERIFY(model.modes.empty());
            QVERIFY(!model.gnssRestartedAt);
            QCOMPARE(model.starts, 0);
            QCOMPARE(model.surveyProbes, 1u);
            QVERIFY(model.wireValid);
        }
    }
}

void cannotContinueSurvey(GPSTestClock& clock)
{
    using Receiver = UBXReceiverModel::Receiver;
    for (auto preset : {Receiver::F9P, Receiver::M8PBase}) {
        for (const auto& [mode, duration, accuracy] : {std::tuple{0u, 180u, 20000u}, {1u, 181u, 20000u}, {1u, 180u, 20001u}, {2u, 180u, 20000u}}) {
            ProfileBench bench(clock, preset);
            auto& model = bench.receiver.model;
            model.retainSurvey(600, duration, accuracy);
            model.timeMode = mode;
            if (mode == 2) {
                model.initialSurveyReply = SurveyReply::Valid;
            }
            QVERIFY(!bench.configure(GPSSurveyAction::Continue));
            QCOMPARE(bench.receiver.commands().size(), mode ? 3 : 2);
            if (mode == 1) {
                const auto detail = bench.runtime.errorDetail();
                QVERIFY(detail.contains(QStringLiteral("QGroundControl requests 180 s and 2.0000 m")));
                QVERIFY(detail.contains(duration == 181 ? QStringLiteral("Receiver requires 181 s and 2.0000 m") : QStringLiteral("Receiver requires 180 s and 2.0001 m")));
            }
            QVERIFY(model.modes.empty());
            QVERIFY(!model.gnssRestartedAt);
            QCOMPARE(bench.receiver.log.count<GPSSurveyReport>(), 0);
            QVERIFY(!bench.runtime.receiverReady());
        }
    }
}

void surveyLimitReadbackFailure(GPSTestClock& clock)
{
    using Receiver = UBXReceiverModel::Receiver;
    for (auto preset : {Receiver::F9P, Receiver::M8PBase}) {
        for (auto action : {GPSSurveyAction::Protect, GPSSurveyAction::Continue}) {
            ProfileBench bench(clock, preset);
            auto& model = bench.receiver.model;
            model.retainSurvey(600, 180, 20000);
            model.readbackReply = UBXReceiverModel::ReadbackReply::Timeout;
            QVERIFY(!bench.configure(action));
            QCOMPARE(bench.runtime.error(), GPSProtocolError::ConsentRequired);
            QVERIFY(bench.runtime.errorDetail().contains(QStringLiteral("600 s")));
            QVERIFY(bench.runtime.errorDetail().contains(QStringLiteral("could not be verified")));
            QCOMPARE(model.configurationWrites, 0);
            QCOMPARE(bench.receiver.commands().size(), 3);
            QCOMPARE(bench.receiver.log.count<GPSSurveyReport>(), 0);
        }
    }
}

void lostSurvey(GPSTestClock& clock)
{
    ProfileBench bench(clock);
    QVERIFY(bench.configure());
    bench.receiver.model.queueSurveyReply(SurveyReply::Active);
    (void) bench.runtime.receive(100ms);
    QVERIFY(bench.receiver.log.latest<GPSSurveyReport>().active);
    bench.receiver.model.queueSurveyReply(SurveyReply::Stopped);
    (void) bench.runtime.receive(100ms);
    QCOMPARE(bench.runtime.error(), GPSProtocolError::Protocol);
    QCOMPARE(bench.receiver.model.starts, 1);
    QCOMPARE(bench.receiver.model.rtcmEnables, 0);
}

void reconfigureDoesNotReuseStopConfirmation(GPSTestClock& clock)
{
    Fixture f(clock);
    f.success(1);
    f.receiver.model = UBXReceiverModel(clock);
    f.receiver.setModel(&f.receiver.faults);
    f.receiver.model.surveyReplies = {SurveyReply::Silent};
    f.timeout();
}

constexpr GPSTest::ProtocolScenario SCENARIOS[] = {
    {"isolated-frame-control", isolatedFrameAndControl},
    {"late-readback-replies", lateReadbackReplies},
    {"checked-wire-codecs", checkedWireCodecs},
    {"optional-command-write-evidence", optionalCommandWriteEvidence},
    {"legacy-rtcm-activation", legacyRTCMActivation},
    {"late-optional-valset-reply", lateOptionalValsetReply},
    {"slow-replies", slowReplies},
    {"acknowledged-and-rejected-in-one-read", acknowledgedAndRejectedInOneRead},
    {"rejected-optional-batch", rejectedOptionalBatch},
    {"legacy-rtcm-rate-polls", legacyRTCMRatePolls},
    {"survey-without-fixed-check", surveyWithoutFixedCheck},
    {"fixed-base-setup-failures", fixedBaseSetupFailures},
    {"legacy-time-mode-poll-ack", legacyTimeModePollAck},
    {"legacy-fixed-readback-failure", legacyFixedReadbackFailure},
    {"slow-legacy-rtcm-activation", slowLegacyRTCMActivation},
    {"stalled-legacy-rtcm-activation", stalledLegacyRTCMActivation},
    {"intermittent-legacy-rtcm-activation", intermittentLegacyRTCMActivation},
    {"integrity-original-receipts", integrityReceipts},
    {"correction-constellations", correctionConstellations},
    {"plan-output-decoded", planOutputDecoded},
    {"antenna-states", antennaStates},
    {"output-overflow", outputOverflow},
    {"control-deadline", controlDeadline},
    {"identification-write-budget", identificationWriteBudget},
    {"identification-retry", identificationRetry},
    {"out-of-range-coordinates", outOfRangeCoordinates},
    {"largest-fixed-accuracy", largestFixedAccuracy},
    {"navigation-fix-flags", navigationFixFlags},
    {"large-satellite-view", largeSatelliteView},
    {"transactional-frames", transactionalFrames},
    {"reentrant-payload", reentrantPayload},
    {"reconfigure-does-not-reuse-stop-confirmation", reconfigureDoesNotReuseStopConfirmation},
    {"survey-preflight", surveyPreflight},
    {"delayed-survey-probe", delayedSurveyProbe},
    {"silent-idle-zed", silentIdleZed},
    {"continue-survey", continueSurvey},
    {"cannot-continue-survey", cannotContinueSurvey},
    {"survey-limit-readback-failure", surveyLimitReadbackFailure},
    {"lost-survey", lostSurvey},
    {"survey-stop-poll-failures", surveyStopPollFailures},
    {"receivers-without-base", receiversWithoutBase},
    {"gps-l5-signal", gpsL5Signal},
    {"fixture-sequences", independentSequences},
    {"fixture-integrity", independentIntegrity},
    {"fixture-navigation", independentNavigation},
    {"invalid-position", invalidPosition},
    {"fixture-survey", independentSurvey},
    {"fixture-base-commands", independentBaseCommands},
    {"fixture-navigation-epochs", navigationEpochs},
    {"fixture-recorded-navigation", recordedNavigation},
};

}  // namespace

void UBXProtocolTest::_scenario_data()
{
    addScenarioRows(SCENARIOS);
}

void UBXProtocolTest::_scenario()
{
    runScenario(SCENARIOS);
}

void UBXProtocolTest::_fixedBaseCheck_data()
{
    using Fix = UBXReceiverModel::RestartPosition;
    using Result = GPSFixedBaseCheck::Result;
    QTest::addColumn<bool>("legacy");
    QTest::addColumn<QList<Fix>>("positions");
    QTest::addColumn<Result>("result");
    const auto row = [](const char* name, QList<Fix> positions, Result result, bool legacy = false) { QTest::newRow(name) << legacy << positions << result; };
    const Fix nearby{.position = {47, 8, 520}};
    const Fix distant{.position = {47, -8, 500}};
    const Fix held{.position = {47, 8, 500}, .delay = 200ms};
    row("near", {held, nearby}, Result::Plausible);
    row("near-legacy", {held, nearby}, Result::Plausible, true);
    row("wrong-sign", {held, distant}, Result::Implausible);
    row("wrong-sign-legacy", {held, distant}, Result::Implausible, true);
    row("no-position", {held}, Result::Unchecked);
    row("no-position-legacy", {held}, Result::Unchecked, true);

    // Both frame boundaries must follow the settle interval for this position to count.
    const Fix split{.position = held.position, .delay = 350ms, .splitAt = 14, .tailDelay = 650ms};
    row("split-held", {split, distant}, Result::Implausible);
    row("split-held-legacy", {split, distant}, Result::Implausible, true);
    row("split-held-only", {split}, Result::Unchecked);
    row("split-valid", {{.position = nearby.position, .splitAt = 86, .tailDelay = 50ms}}, Result::Plausible);

    const Fix timeOnly{.position = distant.position, .delay = 700ms, .fixType = 5};
    const Fix invalid{.position = distant.position, .delay = 800ms, .flags = 0};
    const Fix inaccurate{.position = distant.position, .delay = 900ms, .horizontalAccuracyMm = 50001};
    row("time-only-fix", {timeOnly}, Result::Unchecked);
    row("invalid-fix", {invalid}, Result::Unchecked);
    row("inaccurate-fix", {inaccurate}, Result::Unchecked);
    row("bad-height", {{.position = distant.position, .verticalAccuracyMm = 50001}}, Result::Unchecked);
    row("invalid-latitude", {{.position = {147, -8, 500}}}, Result::Unchecked);
    row("invalid-longitude", {{.position = {47, -181, 500}}}, Result::Unchecked);
    row("valid-after-rejected-fixes", {timeOnly, invalid, inaccurate, nearby}, Result::Plausible);
    // invalidLlh rules out otherwise plausible coordinates. The other flags3 bits include correction age.
    const Fix invalidNear{.position = nearby.position, .flags3 = 0x01};
    const Fix invalidFar{.position = distant.position, .flags3 = 0x05};
    row("invalid-llh-only", {invalidNear}, Result::Unchecked);
    row("invalid-llh-then-far", {invalidNear, distant}, Result::Implausible);
    row("invalid-llh-then-near", {invalidFar, nearby}, Result::Plausible);
    row("correction-age-only", {{.position = distant.position, .flags3 = 0x04}}, Result::Implausible);
    row("horizontal-limit", {{.position = nearby.position, .horizontalAccuracyMm = 50000}}, Result::Plausible);
    row("vertical-limit", {{.position = distant.position, .verticalAccuracyMm = 50000}}, Result::Implausible);
}

void UBXProtocolTest::_fixedBaseCheck()
{
    using Result = GPSFixedBaseCheck::Result;
    QFETCH(bool, legacy);
    QFETCH(QList<UBXReceiverModel::RestartPosition>, positions);
    QFETCH(Result, result);
    GPSTestClock clock;
    Fixture f(clock);
    auto& model = f.receiver.model;
    if (legacy) {
        model.legacy = true;
        model.module = "NEO-M8P";
    }
    model.timeMode = 2;
    model.restartPositions = positions;
    f.base = fixedBaseAt(47, 8, 500, 1);
    const uint64_t started = clock.nowUs();
    QVERIFY(f.configure());
    QVERIFY(f.driver.receiverReady());
    QCOMPARE(model.modes, std::vector<uint32_t>({0, 2}));
    QVERIFY(model.gnssRestartedAt);
    QCOMPARE(model.timeMode, 2U);
    QCOMPARE(model.rtcmEnables, 1U);
    const auto statuses = f.receiver.log.reports<GPSSurveyReport>();
    QCOMPARE(statuses.size(), 2U);
    QVERIFY(!statuses[0].isComplete());
    QVERIFY(statuses[0].fixedCheck && statuses[0].fixedCheck->result == Result::Waiting);
    QVERIFY(statuses[1].isComplete());
    QVERIFY(statuses[1].fixedCheck);
    QCOMPARE(statuses[1].fixedCheck->result, result);
    const auto wait = std::ranges::find(f.evidence(), QByteArray("UBX-NAV-PVT own position"), &GPSConfigurationEvidence::command);
    QVERIFY(wait != f.evidence().end() && !wait->required);
    const auto elapsed = std::chrono::microseconds(clock.nowUs() - started);
    const double apart = statuses[1].fixedCheck->distanceMeters;
    const double accuracy = statuses[1].fixedCheck->measuredAccuracyMeters;
    if (result == Result::Unchecked) {
        QCOMPARE(wait->outcome, GPSCommandOutcome::TimedOut);
        QVERIFY(elapsed >= GPSFixedBaseCheck::WAIT && elapsed < GPSFixedBaseCheck::WAIT + 2s);
        QVERIFY(std::isnan(apart));
        QVERIFY(std::isnan(accuracy));
    } else {
        QCOMPARE(wait->outcome, GPSCommandOutcome::ReadbackVerified);
        QCOMPARE(accuracy, std::hypot(positions.last().horizontalAccuracyMm / 1000., positions.last().verticalAccuracyMm / 1000.));
        QVERIFY(elapsed < GPSFixedBaseCheck::WAIT);
        QVERIFY(result == Result::Plausible ? std::abs(apart - 20) < 0.001 : apart > 1000000);
    }
    QVERIFY(f.log.warnings().isEmpty());
}

void UBXProtocolTest::_fixedBaseReadback_data()
{
    using Disable = UBXReceiverModel::DisableReply;
    using Readback = UBXReceiverModel::ReadbackReply;
    QTest::addColumn<Disable>("disable");
    QTest::addColumn<Readback>("readback");
    QTest::addColumn<bool>("transportFailure");
    QTest::newRow("disable-refused") << Disable::Nak << Readback::Value << false;
    QTest::newRow("wrong-mode") << Disable::Ack << Readback::WrongValue << false;
    QTest::newRow("readback-timeout") << Disable::Ack << Readback::Timeout << false;
    QTest::newRow("readback-rejected") << Disable::Ack << Readback::Nak << false;
    QTest::newRow("readback-io-error") << Disable::Ack << Readback::ReadError << true;
}

void UBXProtocolTest::_fixedBaseReadback()
{
    QFETCH(UBXReceiverModel::DisableReply, disable);
    QFETCH(UBXReceiverModel::ReadbackReply, readback);
    QFETCH(bool, transportFailure);
    GPSTestClock clock;
    Fixture f(clock);
    auto& model = f.receiver.model;
    model.timeMode = 2;
    model.disableReply = disable;
    model.faultReadbackKey = Cfg::TMODE_MODE.id;
    model.readbackReply = readback;
    f.base = fixedBaseAt(47, 8, 500, 1);
    const uint64_t started = clock.nowUs();
    QCOMPARE(f.configure(), !transportFailure);
    QVERIFY(!model.gnssRestartedAt);
    QVERIFY(std::chrono::microseconds(clock.nowUs() - started) < UBX::Plan::REPLY_TIMEOUT + 1s);
    QVERIFY(std::ranges::find(f.evidence(), QByteArray("UBX-NAV-PVT own position"), &GPSConfigurationEvidence::command) == f.evidence().end());
    const auto status = f.receiver.log.latest<GPSSurveyReport>();
    QCOMPARE(status.isComplete(), !transportFailure);
    if (transportFailure) {
        QCOMPARE(f.driver.error(), GPSProtocolError::Transport);
        QCOMPARE(model.rtcmEnables, 0U);
    } else {
        QVERIFY(status.fixedCheck && status.fixedCheck->result == GPSFixedBaseCheck::Result::Unchecked);
        QCOMPARE(model.timeMode, 2U);
        QCOMPARE(model.rtcmEnables, 1U);
    }
}

void UBXProtocolTest::_surveyStop_data()
{
    QTest::addColumn<QList<SurveyReply>>("replies");
    QTest::addColumn<int>("polls");
    QTest::newRow("already-stopped") << QList<SurveyReply>{} << 1;
    QTest::newRow("silent-then-stopped") << QList{SurveyReply::Silent, SurveyReply::Stopped} << 2;
    QTest::newRow("delayed-stop") << QList{SurveyReply::Active, SurveyReply::Active, SurveyReply::Stopped} << 3;
    QTest::newRow("completed-survey-is-not-stopped") << QList{SurveyReply::Valid, SurveyReply::Stopped} << 2;
    QTest::newRow("bad-checksum-is-not-confirmation") << QList{SurveyReply::BadChecksum, SurveyReply::Stopped} << 2;
    QTest::newRow("bad-length-is-not-confirmation") << QList{SurveyReply::BadLength, SurveyReply::Stopped} << 2;
    // Zero polls: the stop is never confirmed, and configuration times out.
    QTest::newRow("active-timeout") << QList{SurveyReply::Active} << 0;
    QTest::newRow("valid-timeout") << QList{SurveyReply::Valid} << 0;
    QTest::newRow("silent-timeout") << QList{SurveyReply::Silent} << 0;
}

void UBXProtocolTest::_surveyStop()
{
    QFETCH(QList<SurveyReply>, replies);
    QFETCH(int, polls);
    const QTest::ThrowOnFailEnabler endRowOnFailure;
    GPSTestClock clock;
    Fixture f(clock);
    if (!replies.isEmpty()) {
        f.receiver.model.surveyReplies = replies;
    }
    if (polls > 0) {
        f.success(static_cast<unsigned>(polls));
        QVERIFY(f.receiver.model.gnssRestartedAt);
        const auto elapsed = std::chrono::microseconds(f.receiver.model.startedAt - *f.receiver.model.gnssRestartedAt);
        QCOMPARE_GE(elapsed, UBX::Plan::GNSS_RESTART_SETTLE + (polls - 1) * UBX::Plan::SURVEY_STOP_POLL);
    } else {
        f.timeout();
    }
}

void UBXProtocolTest::_replyFaults_data()
{
    using Disable = UBXReceiverModel::DisableReply;
    using Readback = UBXReceiverModel::ReadbackReply;
    QTest::addColumn<int>("disable");
    QTest::addColumn<int>("readback");
    QTest::addColumn<GPSCommandOutcome>("outcome");
    QTest::addColumn<GPSProtocolError>("error");
    // A configuration the receiver refused ends in a protocol failure.
    const auto row = [](const char* name, Disable disable, Readback readback, GPSCommandOutcome outcome, GPSProtocolError error = GPSProtocolError::Protocol) {
        QTest::newRow(name) << int(disable) << int(readback) << outcome << error;
    };
    const auto disable = [&row](const char* name, Disable reply, GPSCommandOutcome outcome, GPSProtocolError error = GPSProtocolError::Protocol) {
        row(name, reply, Readback::Value, outcome, error);
    };
    const auto readback = [&row](const char* name, Readback reply, GPSCommandOutcome outcome, GPSProtocolError error = GPSProtocolError::Protocol) {
        row(name, Disable::Ack, reply, outcome, error);
    };
    using Outcome = GPSCommandOutcome;
    readback("answered", Readback::Value, Outcome::Acknowledged, GPSProtocolError::None);
    // Disabling the time mode: anything but its acknowledgement fails the configuration.
    disable("disable-nak", Disable::Nak, Outcome::Rejected);
    disable("disable-timeout", Disable::Timeout, Outcome::TimedOut);
    disable("disable-wrong-ack", Disable::WrongAck, Outcome::TimedOut);
    disable("disable-corrupt-ack", Disable::CorruptAck, Outcome::TimedOut);
    // Reading the time mode back: only the written value verifies it, and a malformed answer is no answer.
    readback("readback-nak", Readback::Nak, Outcome::Rejected);
    readback("readback-wrong-value", Readback::WrongValue, Outcome::Rejected);
    readback("readback-timeout", Readback::Timeout, Outcome::TimedOut);
    readback("readback-ack-only", Readback::AckOnly, Outcome::TimedOut);
    readback("readback-wrong-message", Readback::WrongMessage, Outcome::TimedOut);
    readback("readback-wrong-key", Readback::WrongKey, Outcome::TimedOut);
    readback("readback-wrong-layer", Readback::WrongLayer, Outcome::TimedOut);
    readback("readback-wrong-position", Readback::WrongPosition, Outcome::TimedOut);
    readback("readback-wrong-version", Readback::WrongVersion, Outcome::TimedOut);
    readback("readback-corrupt", Readback::Corrupt, Outcome::TimedOut);
    readback("readback-truncated", Readback::Truncated, Outcome::TimedOut);
    readback("readback-duplicate-value", Readback::DuplicateValue, Outcome::TimedOut);
    readback("readback-oversized", Readback::Oversized, Outcome::TimedOut);
    readback("readback-write-error", Readback::WriteError, Outcome::TransportError, GPSProtocolError::Transport);
    readback("readback-read-error", Readback::ReadError, Outcome::TransportError, GPSProtocolError::Transport);
}

void UBXProtocolTest::_replyFaults()
{
    QFETCH(int, disable);
    QFETCH(int, readback);
    QFETCH(GPSCommandOutcome, outcome);
    QFETCH(GPSProtocolError, error);
    GPSTestClock clock;
    ProfileBench bench(clock);
    bench.receiver.model.disableReply = static_cast<UBXReceiverModel::DisableReply>(disable);
    bench.receiver.model.readbackReply = static_cast<UBXReceiverModel::ReadbackReply>(readback);
    const bool answered = outcome == GPSCommandOutcome::Acknowledged;
    QCOMPARE(bench.configure(), answered);
    QCOMPARE(bench.runtime.error(), error);
    QVERIFY(!bench.receiver.log.commands.empty());
    // The last command is the one the fault hit, unless the configuration succeeded.
    const auto& last = bench.receiver.log.commands.back();
    QCOMPARE(last.outcome, outcome);
    if (!answered) {
        QCOMPARE(last.command.startsWith("UBX-CFG-VALGET"), readback != int(UBXReceiverModel::ReadbackReply::Value));
        // An aborted configuration never restarts the survey.
        QCOMPARE(bench.receiver.model.starts, 0);
    }
}

UT_REGISTER_TEST_LIGHTWEIGHT(UBXProtocolTest)
