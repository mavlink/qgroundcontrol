#include "LogFileParserTest.h"

#include "DataFlashTestLog.h"
#include "LogFileParser.h"
#include "LogViewerDataFlashParser.h"
#include "LogViewerULogParser.h"

#include <cmath>
#include <cstring>
#include <functional>
#include <vector>

#include <QtCore/QByteArray>
#include <QtCore/QDir>
#include <QtCore/QDateTime>
#include <QtCore/QPointF>
#include <QtCore/QTemporaryFile>
#include <QtCore/QThreadPool>
#include <QtCore/QTimeZone>
#include <QtCore/QVariantList>
#include <QtTest/QSignalSpy>

#include <ulog_cpp/messages.hpp>
#include <ulog_cpp/writer.hpp>

// ============================================================================
// In-memory ULog builder helpers
// ============================================================================

namespace {

// Build a minimal but complete ULog byte stream via ulog_cpp::Writer.
// Callers add formats, subscriptions, and data messages via the callbacks.
using WriterFn = std::function<void(ulog_cpp::Writer &)>;

QByteArray buildULog(WriterFn headerFn, WriterFn dataFn, uint64_t headerTimestampUs = 0)
{
    std::vector<uint8_t> buffer;
    ulog_cpp::Writer writer([&](const uint8_t *data, int length) {
        buffer.insert(buffer.end(), data, data + length);
    });

    writer.fileHeader(ulog_cpp::FileHeader{headerTimestampUs});
    if (headerFn) {
        headerFn(writer);
    }
    writer.headerComplete();
    if (dataFn) {
        dataFn(writer);
    }

    return QByteArray(reinterpret_cast<const char *>(buffer.data()), static_cast<int>(buffer.size()));
}

// Write bytes to a QTemporaryFile with a given suffix and leave it closed.
// Returns false if writing failed.
bool writeTempFile(QTemporaryFile &tmp, const QByteArray &bytes)
{
    if (!tmp.open()) {
        return false;
    }
    const bool ok = (tmp.write(bytes) == bytes.size());
    tmp.close();
    return ok;
}

std::vector<uint8_t> makePayload64Float(uint64_t ts, float value)
{
    std::vector<uint8_t> buf(12);
    memcpy(buf.data(),     &ts,    8);
    memcpy(buf.data() + 8, &value, 4);
    return buf;
}

std::vector<uint8_t> makePayload64Int32(uint64_t ts, int32_t value)
{
    std::vector<uint8_t> buf(12);
    memcpy(buf.data(),     &ts,    8);
    memcpy(buf.data() + 8, &value, 4);
    return buf;
}

} // anonymous namespace

// ============================================================================
// Tests
// ============================================================================

void LogFileParserTest::_parseULogNumericTopicTest()
{
    const QByteArray bytes = buildULog(
        [](ulog_cpp::Writer &w) {
            w.messageFormat(ulog_cpp::MessageFormat{
                "sensor_combined",
                {ulog_cpp::Field{"uint64_t", "timestamp"},
                 ulog_cpp::Field{"float", "gyro_rad_x"}}
            });
        },
        [](ulog_cpp::Writer &w) {
            w.addLoggedMessage(ulog_cpp::AddLoggedMessage{0, 1, "sensor_combined"});
            // Two samples
            w.data(ulog_cpp::Data{1, makePayload64Float(500000ULL, 0.1f)});
            w.data(ulog_cpp::Data{1, makePayload64Float(1000000ULL, 0.2f)});
        });

    QTemporaryFile tmp;
    tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/logtest_XXXXXX.ulg"));
    QVERIFY(writeTempFile(tmp, bytes));

    LogFileParser parser;
    QVERIFY(parser.parseFile(tmp.fileName()));
    QVERIFY(parser.parseComplete());
    QCOMPARE(parser.parseError(), QString());

    // Field should appear in both available and plottable lists
    QVERIFY(parser.availableFields().contains(QStringLiteral("sensor_combined.gyro_rad_x")));
    QVERIFY(parser.plottableFields().contains(QStringLiteral("sensor_combined.gyro_rad_x")));

    // timestamp pseudo-field must NOT be plottable
    QVERIFY(!parser.plottableFields().contains(QStringLiteral("sensor_combined.timestamp")));

    // fieldSamples returns two points
    const QVariantList samples = parser.fieldSamples(QStringLiteral("sensor_combined.gyro_rad_x"));
    QCOMPARE(samples.size(), 2);
    QVERIFY(qAbs(samples[0].toPointF().x() - 0.5) < 1e-5);
    QVERIFY(qAbs(samples[0].toPointF().y() - 0.1) < 1e-5);
    QVERIFY(qAbs(samples[1].toPointF().x() - 1.0) < 1e-5);
    QVERIFY(qAbs(samples[1].toPointF().y() - 0.2) < 1e-5);
}

void LogFileParserTest::_parseULogArrayFieldTest()
{
    const auto makePayload = [](uint64_t ts, float c0, float c1, float c2) {
        std::vector<uint8_t> buf(8 + 3 * sizeof(float));
        const float control[3] = {c0, c1, c2};
        memcpy(buf.data(), &ts, 8);
        memcpy(buf.data() + 8, control, sizeof(control));
        return buf;
    };

    const QByteArray bytes = buildULog(
        [](ulog_cpp::Writer& w) {
            w.messageFormat(ulog_cpp::MessageFormat{
                "actuator_motors", {ulog_cpp::Field{"uint64_t", "timestamp"}, ulog_cpp::Field{"float", "control", 3}}});
        },
        [&makePayload](ulog_cpp::Writer& w) {
            w.addLoggedMessage(ulog_cpp::AddLoggedMessage{0, 1, "actuator_motors"});
            w.data(ulog_cpp::Data{1, makePayload(500000ULL, 0.1f, 0.2f, 0.3f)});
            w.data(ulog_cpp::Data{1, makePayload(1000000ULL, 0.4f, 0.5f, 0.6f)});
        });

    QTemporaryFile tmp;
    tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/logtest_XXXXXX.ulg"));
    QVERIFY(writeTempFile(tmp, bytes));

    LogFileParser parser;
    QVERIFY(parser.parseFile(tmp.fileName()));
    QVERIFY(parser.parseComplete());

    const QStringList expectedFields = {
        QStringLiteral("actuator_motors.control[0]"),
        QStringLiteral("actuator_motors.control[1]"),
        QStringLiteral("actuator_motors.control[2]"),
    };
    QCOMPARE(parser.plottableFields(), expectedFields);

    const QVariantList samples = parser.fieldSamples(QStringLiteral("actuator_motors.control[2]"));
    QCOMPARE(samples.size(), 2);
    QVERIFY(qAbs(samples[0].toPointF().x() - 0.5) < 1e-5);
    QVERIFY(qAbs(samples[0].toPointF().y() - 0.3) < 1e-5);
    QVERIFY(qAbs(samples[1].toPointF().x() - 1.0) < 1e-5);
    QVERIFY(qAbs(samples[1].toPointF().y() - 0.6) < 1e-5);
}

void LogFileParserTest::_parseULogNestedArrayFieldTest()
{
    // esc_status { uint64 timestamp; uint8 esc_count; esc_report esc[2] }
    // esc_report { int32 esc_rpm; float esc_voltage }
    const auto makePayload = [](uint64_t ts, int32_t rpm0, float volt0, int32_t rpm1, float volt1) {
        std::vector<uint8_t> buf;
        const auto append = [&buf](const auto& value) {
            const auto* bytes = reinterpret_cast<const uint8_t*>(&value);
            buf.insert(buf.end(), bytes, bytes + sizeof(value));
        };
        const uint8_t escCount = 2;
        append(ts);
        append(escCount);
        append(rpm0);
        append(volt0);
        append(rpm1);
        append(volt1);
        return buf;
    };

    const QByteArray bytes = buildULog(
        [](ulog_cpp::Writer& w) {
            w.messageFormat(ulog_cpp::MessageFormat{
                "esc_report", {ulog_cpp::Field{"int32_t", "esc_rpm"}, ulog_cpp::Field{"float", "esc_voltage"}}});
            w.messageFormat(ulog_cpp::MessageFormat{
                "esc_status",
                {ulog_cpp::Field{"uint64_t", "timestamp"}, ulog_cpp::Field{"uint8_t", "esc_count"},
                 ulog_cpp::Field{"esc_report", "esc", 2}}});
        },
        [&makePayload](ulog_cpp::Writer& w) {
            w.addLoggedMessage(ulog_cpp::AddLoggedMessage{0, 1, "esc_status"});
            w.data(ulog_cpp::Data{1, makePayload(500000ULL, 1000, 15.1f, 1100, 15.2f)});
            w.data(ulog_cpp::Data{1, makePayload(1000000ULL, 2000, 14.9f, 2100, 14.8f)});
        });

    QTemporaryFile tmp;
    tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/logtest_XXXXXX.ulg"));
    QVERIFY(writeTempFile(tmp, bytes));

    LogFileParser parser;
    QVERIFY(parser.parseFile(tmp.fileName()));
    QVERIFY(parser.parseComplete());

    const QStringList expectedFields = {
        QStringLiteral("esc_status.esc[0].esc_rpm"), QStringLiteral("esc_status.esc[0].esc_voltage"),
        QStringLiteral("esc_status.esc[1].esc_rpm"), QStringLiteral("esc_status.esc[1].esc_voltage"),
        QStringLiteral("esc_status.esc_count"),
    };
    QCOMPARE(parser.plottableFields(), expectedFields);

    const QVariantList rpm1 = parser.fieldSamples(QStringLiteral("esc_status.esc[1].esc_rpm"));
    QCOMPARE(rpm1.size(), 2);
    QVERIFY(qAbs(rpm1[0].toPointF().y() - 1100.0) < 1e-5);
    QVERIFY(qAbs(rpm1[1].toPointF().y() - 2100.0) < 1e-5);

    const QVariantList volt0 = parser.fieldSamples(QStringLiteral("esc_status.esc[0].esc_voltage"));
    QCOMPARE(volt0.size(), 2);
    QVERIFY(qAbs(volt0[0].toPointF().y() - 15.1) < 1e-5);
    QVERIFY(qAbs(volt0[1].toPointF().y() - 14.9) < 1e-5);
}

void LogFileParserTest::_parseULogParameterTest()
{
    const QByteArray bytes = buildULog(
        [](ulog_cpp::Writer &w) {
            // Include a format so the file is fully valid
            w.messageFormat(ulog_cpp::MessageFormat{
                "sensor_combined",
                {ulog_cpp::Field{"uint64_t", "timestamp"},
                 ulog_cpp::Field{"float", "gyro_rad_x"}}
            });
            // Parameter in header section — name only, type inferred from value type
            w.parameter(ulog_cpp::Parameter{"MY_PARAM", 42.0f});
        },
        [](ulog_cpp::Writer &w) {
            w.addLoggedMessage(ulog_cpp::AddLoggedMessage{0, 1, "sensor_combined"});
            w.data(ulog_cpp::Data{1, makePayload64Float(500000ULL, 0.0f)});
        });

    QTemporaryFile tmp;
    tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/logtest_XXXXXX.ulg"));
    QVERIFY(writeTempFile(tmp, bytes));

    LogFileParser parser;
    QVERIFY(parser.parseFile(tmp.fileName()));
    QVERIFY(parser.parseComplete());

    QCOMPARE(parser.parameters().count(), 1);
    const QVariantMap param = parser.parameters().first().toMap();
    QCOMPARE(param.value(QStringLiteral("name")).toString(), QStringLiteral("MY_PARAM"));
    QVERIFY(qAbs(param.value(QStringLiteral("value")).toDouble() - 42.0) < 1e-5);
}

void LogFileParserTest::_parseULogWarningEventTest()
{
    const QByteArray bytes = buildULog(
        [](ulog_cpp::Writer &) {},
        [](ulog_cpp::Writer &w) {
            // Warning-level message → should appear in both messages AND events
            w.logging(ulog_cpp::Logging{
                ulog_cpp::Logging::Level::Warning,
                "Low battery warning",
                500000ULL
            });
            // Debug-level message → messages only, NOT events
            w.logging(ulog_cpp::Logging{
                ulog_cpp::Logging::Level::Debug,
                "Debug info",
                1000000ULL
            });
        });

    QTemporaryFile tmp;
    tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/logtest_XXXXXX.ulg"));
    QVERIFY(writeTempFile(tmp, bytes));

    LogFileParser parser;
    QVERIFY(parser.parseFile(tmp.fileName()));

    QCOMPARE(parser.messages().count(), 2);
    QCOMPARE(parser.events().count(), 1);

    const QVariantMap ev = parser.events().first().toMap();
    QCOMPARE(ev.value(QStringLiteral("type")).toString(), QStringLiteral("warning"));
    QVERIFY(ev.value(QStringLiteral("description")).toString().contains(QStringLiteral("Low battery")));
}

void LogFileParserTest::_parseULogModeSegmentsTest()
{
    // Two nav_state changes: Manual(0) at t=0.5s, then Mission(3) at t=1.0s
    const QByteArray bytes = buildULog(
        [](ulog_cpp::Writer &w) {
            w.messageFormat(ulog_cpp::MessageFormat{
                "vehicle_status",
                {ulog_cpp::Field{"uint64_t", "timestamp"},
                 ulog_cpp::Field{"int32_t", "nav_state"}}
            });
        },
        [](ulog_cpp::Writer &w) {
            w.addLoggedMessage(ulog_cpp::AddLoggedMessage{0, 2, "vehicle_status"});
            w.data(ulog_cpp::Data{2, makePayload64Int32(500000ULL,  0)});  // Manual
            w.data(ulog_cpp::Data{2, makePayload64Int32(1000000ULL, 3)});  // Mission
            w.data(ulog_cpp::Data{2, makePayload64Int32(2000000ULL, 3)});  // Mission (continues)
        });

    QTemporaryFile tmp;
    tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/logtest_XXXXXX.ulg"));
    QVERIFY(writeTempFile(tmp, bytes));

    LogFileParser parser;
    QVERIFY(parser.parseFile(tmp.fileName()));

    // Should have two mode segments: Manual and Mission
    QVERIFY(parser.modeSegments().count() >= 2);

    const QStringList modes = [&]() {
        QStringList list;
        for (const QVariant &seg : parser.modeSegments()) {
            list << seg.toMap().value(QStringLiteral("mode")).toString();
        }
        return list;
    }();

    QVERIFY(modes.contains(QStringLiteral("Manual")));
    QVERIFY(modes.contains(QStringLiteral("Mission")));
}

void LogFileParserTest::_parseULogStaleInitialSamplesTest()
{
    // PX4 logs each topic's last value when logging starts, keeping its original (older) timestamp
    constexpr uint64_t logStartUs = 148300000ULL;
    const QByteArray bytes = buildULog(
        [](ulog_cpp::Writer& w) {
            w.messageFormat(ulog_cpp::MessageFormat{
                "transponder_report",
                {ulog_cpp::Field{"uint64_t", "timestamp"}, ulog_cpp::Field{"float", "altitude"}}});
            w.messageFormat(ulog_cpp::MessageFormat{
                "sensor_combined", {ulog_cpp::Field{"uint64_t", "timestamp"}, ulog_cpp::Field{"float", "gyro_rad_x"}}});
        },
        [](ulog_cpp::Writer& w) {
            w.addLoggedMessage(ulog_cpp::AddLoggedMessage{0, 1, "transponder_report"});
            w.addLoggedMessage(ulog_cpp::AddLoggedMessage{0, 2, "sensor_combined"});
            w.data(ulog_cpp::Data{1, makePayload64Float(0ULL, 42.0f)});
            w.data(ulog_cpp::Data{2, makePayload64Float(logStartUs + 20000ULL, 0.1f)});
            w.data(ulog_cpp::Data{2, makePayload64Float(212500000ULL, 0.2f)});
        },
        logStartUs);

    QTemporaryFile tmp;
    tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/logtest_XXXXXX.ulg"));
    QVERIFY(writeTempFile(tmp, bytes));

    LogFileParser parser;
    QVERIFY(parser.parseFile(tmp.fileName()));

    QCOMPARE_LT(qAbs(parser.minTimestamp() - 148.3), 1e-6);
    QCOMPARE_LT(qAbs(parser.maxTimestamp() - 212.5), 1e-6);

    const QVariantList stale = parser.fieldSamples(QStringLiteral("transponder_report.altitude"));
    QCOMPARE(stale.size(), 1);
    QCOMPARE_LT(qAbs(stale[0].toPointF().x() - 148.3), 1e-6);
    QCOMPARE_LT(qAbs(stale[0].toPointF().y() - 42.0), 1e-5);

    const QVariantList fresh = parser.fieldSamples(QStringLiteral("sensor_combined.gyro_rad_x"));
    QCOMPARE(fresh.size(), 2);
    QCOMPARE_LT(qAbs(fresh[0].toPointF().x() - 148.32), 1e-6);
}

void LogFileParserTest::_parseULogDropoutTest()
{
    const QByteArray bytes = buildULog(
        [](ulog_cpp::Writer &w) {
            w.messageFormat(ulog_cpp::MessageFormat{
                "sensor_combined",
                {ulog_cpp::Field{"uint64_t", "timestamp"},
                 ulog_cpp::Field{"float", "gyro_rad_x"}}
            });
        },
        [](ulog_cpp::Writer &w) {
            w.addLoggedMessage(ulog_cpp::AddLoggedMessage{0, 1, "sensor_combined"});
            w.data(ulog_cpp::Data{1, makePayload64Float(500000ULL, 1.0f)});
            // 100 ms dropout after the data message
            w.dropout(ulog_cpp::Dropout{100});
        });

    QTemporaryFile tmp;
    tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/logtest_XXXXXX.ulg"));
    QVERIFY(writeTempFile(tmp, bytes));

    LogFileParser parser;
    QVERIFY(parser.parseFile(tmp.fileName()));

    QCOMPARE(parser.dropouts().count(), 1);

    const QVariantMap dropout = parser.dropouts().first().toMap();
    // start should be around 0.5 s (the timestamp of the preceding data message)
    const double start = dropout.value(QStringLiteral("start")).toDouble();
    const double end   = dropout.value(QStringLiteral("end")).toDouble();
    QVERIFY(start >= 0.0);
    QVERIFY(end > start);
    // Duration should be approximately 0.1 s
    QVERIFY(qAbs((end - start) - 0.1) < 0.01);
}

void LogFileParserTest::_parseULogInvalidFileTest()
{
    QTemporaryFile tmp;
    tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/logtest_XXXXXX.ulg"));
    QVERIFY(tmp.open());
    tmp.write("this is not a valid ulg file", 28);
    tmp.close();

    LogFileParser parser;
    QVERIFY(!parser.parseFile(tmp.fileName()));
    QVERIFY(!parser.parseComplete());
    QVERIFY(!parser.parseError().isEmpty());
}

void LogFileParserTest::_parseDataFlashRegressionTest()
{
    // Build a minimal DataFlash binary log to verify the .bin parse path
    // still works via LogFileParser (regression guard for APMDataFlashLogParser).
    auto makeFmt = [](uint8_t type, uint8_t len, const char *name,
                      const char *fmt, const char *cols) -> QByteArray {
        QByteArray p(86, '\0');
        p[0] = static_cast<char>(type);
        p[1] = static_cast<char>(len);
        memcpy(p.data() + 2,  name, qMin<int>(4,  static_cast<int>(strlen(name))));
        memcpy(p.data() + 6,  fmt,  qMin<int>(16, static_cast<int>(strlen(fmt))));
        memcpy(p.data() + 22, cols, qMin<int>(64, static_cast<int>(strlen(cols))));
        return p;
    };
    auto appendMsg = [](QByteArray &b, uint8_t type, const QByteArray &payload) {
        b.append(static_cast<char>(0xA3));
        b.append(static_cast<char>(0x95));
        b.append(static_cast<char>(type));
        b.append(payload);
    };
    auto makeParam = [](const char *name, float value) -> QByteArray {
        QByteArray p(20, '\0');
        memcpy(p.data(), name, qMin<int>(16, static_cast<int>(strlen(name))));
        memcpy(p.data() + 16, &value, sizeof(value));
        return p;
    };

    QByteArray bytes;
    appendMsg(bytes, 128, makeFmt(150, 23, "PARM", "Nf", "Name,Value"));
    appendMsg(bytes, 150, makeParam("ARMING_CHECK", 1.0f));

    QTemporaryFile tmp;
    tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/logtest_XXXXXX.bin"));
    QVERIFY(writeTempFile(tmp, bytes));

    LogFileParser parser;
    QVERIFY(parser.parseFile(tmp.fileName()));
    QVERIFY(parser.parseComplete());
    QCOMPARE(parser.parameters().count(), 1);
}

void LogFileParserTest::_parseUnsupportedExtensionTest()
{
    QTemporaryFile tmp;
    tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/logtest_XXXXXX.txt"));
    QVERIFY(tmp.open());
    tmp.write("dummy", 5);
    tmp.close();

    LogFileParser parser;
    QVERIFY(!parser.parseFile(tmp.fileName()));
    QVERIFY(!parser.parseComplete());
    QVERIFY(!parser.parseError().isEmpty());
}

void LogFileParserTest::_fieldSamplesFilteredComprehensiveTest()
{
    // -----------------------------------------------------------------------
    // Dataset: 500 samples, t_i = (i*2000 + 1000) μs  for i = 0..499
    //          → 0.001 s, 0.003 s, ..., 0.999 s  (step = 0.002 s)
    //
    // 10 macro-buckets  b = 0..9, each containing 50 consecutive samples.
    // Within macro-bucket b  (i = b*50 + offset, offset = 0..49):
    //   offset  0  → y =  1000.0 + b   unique "first" per bucket
    //   offset 15  → y = -9999.0       global minimum
    //   offset 30  → y = +9999.0       global maximum
    //   offset 49  → y = -(1000.0 + b) unique "last" per bucket
    //   all other  → y =  0.0
    //
    // With filter range [0.0, 1.0] and pixelWidth=10, col = floor(t*10),
    // so macro-bucket b maps exactly to pixel column b (verified analytically).
    // 500 > 4×10=40 → filtering applies; expected output = 40 points.
    // -----------------------------------------------------------------------
    const QByteArray bytes = buildULog(
        [](ulog_cpp::Writer &w) {
            w.messageFormat(ulog_cpp::MessageFormat{
                "sens",
                {ulog_cpp::Field{"uint64_t", "timestamp"},
                 ulog_cpp::Field{"float",    "val"}}
            });
        },
        [](ulog_cpp::Writer &w) {
            w.addLoggedMessage(ulog_cpp::AddLoggedMessage{0, 1, "sens"});
            for (int i = 0; i < 500; i++) {
                const uint64_t ts     = static_cast<uint64_t>(i) * 2000ULL + 1000ULL;
                const int      b      = i / 50;   // macro-bucket 0..9
                const int      offset = i % 50;   // position within bucket
                float y = 0.0f;
                if      (offset ==  0) y =  1000.0f + static_cast<float>(b);
                else if (offset == 15) y = -9999.0f;
                else if (offset == 30) y = +9999.0f;
                else if (offset == 49) y = -(1000.0f + static_cast<float>(b));
                w.data(ulog_cpp::Data{1, makePayload64Float(ts, y)});
            }
        });

    QTemporaryFile tmp;
    tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/logtest_XXXXXX.ulg"));
    QVERIFY(writeTempFile(tmp, bytes));

    LogFileParser parser;
    QVERIFY(parser.parseFile(tmp.fileName()));
    QCOMPARE(parser.fieldSamples(QStringLiteral("sens.val")).size(), 500);

    // -----------------------------------------------------------------------
    // Full range [0.0, 1.0], pixelWidth=10
    // 500 > 4×10=40 → filtering; one pixel column per macro-bucket.
    // Each bucket has 4 distinct landmarks → exactly 40 output points.
    // -----------------------------------------------------------------------
    {
        const QVariantList result = parser.fieldSamplesFiltered(
            QStringLiteral("sens.val"), 0.0, 1.0, 10);

        QCOMPARE(result.size(), 40);

        int minCount = 0, maxCount = 0, firstCount = 0, lastCount = 0;
        for (const QVariant &v : result) {
            const double y = v.toPointF().y();
            if (qAbs(y - (-9999.0)) < 0.01) ++minCount;
            if (qAbs(y - (+9999.0)) < 0.01) ++maxCount;
            if (y >= 1000.0 && y <= 1009.0)   ++firstCount;  // 1000+b, b=0..9
            if (y <= -1000.0 && y >= -1009.0)  ++lastCount;  // -(1000+b)
        }
        QCOMPARE(minCount,   10);  // one per bucket
        QCOMPARE(maxCount,   10);
        QCOMPARE(firstCount, 10);
        QCOMPARE(lastCount,  10);

        for (int i = 1; i < result.size(); i++) {
            QVERIFY(result[i].toPointF().x() >= result[i - 1].toPointF().x());
        }
    }

    // -----------------------------------------------------------------------
    // Passthrough: pixelWidth=500 → threshold 4×500=2000 ≥ 500 → no filtering
    // -----------------------------------------------------------------------
    {
        const QVariantList result = parser.fieldSamplesFiltered(
            QStringLiteral("sens.val"), 0.0, 1.0, 500);
        QCOMPARE(result.size(), 500);
    }

    // -----------------------------------------------------------------------
    // Zoom: first half [0.0, 0.5], pixelWidth=10
    // Slice = 250 samples (i=0..249) > 40 → filtering; 10 sub-buckets of 25.
    // Sub-buckets 0,2,4,6,8 contain the min; sub-buckets 1,3,5,7,9 the max.
    // -----------------------------------------------------------------------
    {
        const QVariantList result = parser.fieldSamplesFiltered(
            QStringLiteral("sens.val"), 0.0, 0.5, 10);

        QVERIFY(result.size() > 0);
        QVERIFY(result.size() <= 40);

        int minCount = 0, maxCount = 0;
        for (const QVariant &v : result) {
            const QPointF p = v.toPointF();
            QVERIFY(p.x() >= 0.0 && p.x() <= 0.5);
            if (qAbs(p.y() - (-9999.0)) < 0.01) ++minCount;
            if (qAbs(p.y() - (+9999.0)) < 0.01) ++maxCount;
        }
        QCOMPARE(minCount, 5);
        QCOMPARE(maxCount, 5);

        for (int i = 1; i < result.size(); i++) {
            QVERIFY(result[i].toPointF().x() >= result[i - 1].toPointF().x());
        }
    }

    // -----------------------------------------------------------------------
    // Zoom: single macro-bucket [0.0, 0.1], pixelWidth=10
    // Slice = 50 samples > 40 → filtering; 10 sub-buckets of 5 samples each.
    // Macro-bucket 0 landmarks land in distinct sub-buckets:
    //   offset  0 → col 0  (y =  1000.0  first of b=0)
    //   offset 15 → col 3  (y = -9999.0)
    //   offset 30 → col 6  (y = +9999.0)
    //   offset 49 → col 9  (y = -1000.0  last of b=0)
    // -----------------------------------------------------------------------
    {
        const QVariantList result = parser.fieldSamplesFiltered(
            QStringLiteral("sens.val"), 0.0, 0.1, 10);

        QVERIFY(result.size() > 0);
        QVERIFY(result.size() <= 40);

        bool hasFirst = false, hasMin = false, hasMax = false, hasLast = false;
        for (const QVariant &v : result) {
            const QPointF p = v.toPointF();
            QVERIFY(p.x() >= 0.0 && p.x() <= 0.1);
            if (qAbs(p.y() -   1000.0) < 0.01) hasFirst = true;
            if (qAbs(p.y() - (-9999.0)) < 0.01) hasMin   = true;
            if (qAbs(p.y() -   9999.0) < 0.01) hasMax   = true;
            if (qAbs(p.y() - (-1000.0)) < 0.01) hasLast  = true;
        }
        QVERIFY(hasFirst);
        QVERIFY(hasMin);
        QVERIFY(hasMax);
        QVERIFY(hasLast);

        for (int i = 1; i < result.size(); i++) {
            QVERIFY(result[i].toPointF().x() >= result[i - 1].toPointF().x());
        }
    }

    // -----------------------------------------------------------------------
    // Out-of-range: no samples in [5.0, 6.0] → empty result
    // -----------------------------------------------------------------------
    {
        const QVariantList result = parser.fieldSamplesFiltered(
            QStringLiteral("sens.val"), 5.0, 6.0, 100);
        QCOMPARE(result.size(), 0);
    }
}

// ============================================================================
// gpsPath() tests
// ============================================================================

namespace {

// Build a ULog payload: uint64_t timestamp + two doubles (lat, lon).
std::vector<uint8_t> makePayload64DoubleDouble(uint64_t ts, double lat, double lon)
{
    std::vector<uint8_t> buf(24);
    memcpy(buf.data(),      &ts,  8);
    memcpy(buf.data() +  8, &lat, 8);
    memcpy(buf.data() + 16, &lon, 8);
    return buf;
}

// Build a DataFlash payload for a POS message: Q (uint64) + L (int32) + L (int32).
// 'L' format = int32 stored as degrees * 1e7.
QByteArray makePOSPayload(uint64_t timeUs, double latDeg, double lonDeg)
{
    QByteArray payload(16, '\0');
    memcpy(payload.data(), &timeUs, 8);
    const int32_t latRaw = static_cast<int32_t>(latDeg * 1.0e7);
    const int32_t lonRaw = static_cast<int32_t>(lonDeg * 1.0e7);
    memcpy(payload.data() + 8,  &latRaw, 4);
    memcpy(payload.data() + 12, &lonRaw, 4);
    return payload;
}

using DataFlashTestLog::appendBinMessage;
using DataFlashTestLog::makeFmtPayloadStr;

// DataFlash GPS message payload: Q(TimeUS) + H(GWk) + I(GMS) = 14 bytes
QByteArray makeGPSBinPayload(uint64_t timeUs, uint16_t gwk, uint32_t gms)
{
    QByteArray payload(14, '\0');
    memcpy(payload.data(),      &timeUs, 8);
    memcpy(payload.data() + 8,  &gwk,   2);
    memcpy(payload.data() + 10, &gms,   4);
    return payload;
}

// ULog payload: two consecutive uint64_t fields (e.g. timestamp + time_utc_usec)
std::vector<uint8_t> makePayloadUint64Uint64(uint64_t a, uint64_t b)
{
    std::vector<uint8_t> buf(16);
    memcpy(buf.data(),     &a, 8);
    memcpy(buf.data() + 8, &b, 8);
    return buf;
}

// ULog payload: uint64_t timestamp followed by a nested message (e.g. vehicle_gnss.receiver)
std::vector<uint8_t> makePayloadTimestampNested(uint64_t ts, const std::vector<uint8_t>& nested)
{
    std::vector<uint8_t> buf(8);
    memcpy(buf.data(), &ts, 8);
    buf.insert(buf.end(), nested.begin(), nested.end());
    return buf;
}

} // anonymous namespace

void LogFileParserTest::_gpsPathULogVehicleGlobalPositionTest()
{
    // Build a ULog with vehicle_global_position containing lat/lon as double (degrees).
    // Three samples at known coordinates.
    struct Sample { double lat; double lon; };
    static const Sample samples[] = {
        { 47.397742, 8.545594 },
        { 47.397800, 8.545700 },
        { 47.397900, 8.545800 },
    };

    const QByteArray bytes = buildULog(
        [](ulog_cpp::Writer &w) {
            w.messageFormat(ulog_cpp::MessageFormat{
                "vehicle_global_position",
                {ulog_cpp::Field{"uint64_t", "timestamp"},
                 ulog_cpp::Field{"double",   "lat"},
                 ulog_cpp::Field{"double",   "lon"}}
            });
        },
        [](ulog_cpp::Writer &w) {
            w.addLoggedMessage(ulog_cpp::AddLoggedMessage{0, 1, "vehicle_global_position"});
            uint64_t ts = 500000ULL;
            for (const auto &s : samples) {
                w.data(ulog_cpp::Data{1, makePayload64DoubleDouble(ts, s.lat, s.lon)});
                ts += 500000ULL;
            }
        });

    QTemporaryFile tmp;
    tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/logtest_XXXXXX.ulg"));
    QVERIFY(writeTempFile(tmp, bytes));

    LogFileParser parser;
    QVERIFY(parser.parseFile(tmp.fileName()));
    QVERIFY(parser.parseComplete());

    const QVariantList path = parser.gpsPath();
    QCOMPARE(path.size(), static_cast<int>(std::size(samples)));

    for (int i = 0; i < path.size(); i++) {
        const QGeoCoordinate coord = path[i].value<QGeoCoordinate>();
        QVERIFY(qAbs(coord.latitude() - samples[i].lat) < 1e-6);
        QVERIFY(qAbs(coord.longitude() - samples[i].lon) < 1e-6);
    }
}

void LogFileParserTest::_gpsPathULogVehicleGpsPositionLatDegTest()
{
    // Simulates newer PX4 firmware that logs vehicle_gps_position with
    // latitude_deg/longitude_deg (double, degrees) instead of lat/lon.
    // vehicle_global_position is intentionally absent to confirm fallback.
    struct Sample { double lat; double lon; };
    static const Sample samples[] = {
        { 47.397742, 8.545594 },
        { 47.397800, 8.545700 },
        { 47.397900, 8.545800 },
    };

    const QByteArray bytes = buildULog(
        [](ulog_cpp::Writer &w) {
            w.messageFormat(ulog_cpp::MessageFormat{
                "vehicle_gps_position",
                {ulog_cpp::Field{"uint64_t", "timestamp"},
                 ulog_cpp::Field{"double",   "latitude_deg"},
                 ulog_cpp::Field{"double",   "longitude_deg"}}
            });
        },
        [](ulog_cpp::Writer &w) {
            w.addLoggedMessage(ulog_cpp::AddLoggedMessage{0, 1, "vehicle_gps_position"});
            uint64_t ts = 500000ULL;
            for (const auto &s : samples) {
                w.data(ulog_cpp::Data{1, makePayload64DoubleDouble(ts, s.lat, s.lon)});
                ts += 500000ULL;
            }
        });

    QTemporaryFile tmp;
    tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/logtest_XXXXXX.ulg"));
    QVERIFY(writeTempFile(tmp, bytes));

    LogFileParser parser;
    QVERIFY(parser.parseFile(tmp.fileName()));
    QVERIFY(parser.parseComplete());

    const QVariantList path = parser.gpsPath();
    QCOMPARE(path.size(), static_cast<int>(std::size(samples)));

    for (int i = 0; i < path.size(); i++) {
        const QGeoCoordinate coord = path[i].value<QGeoCoordinate>();
        QVERIFY(qAbs(coord.latitude() - samples[i].lat) < 1e-6);
        QVERIFY(qAbs(coord.longitude() - samples[i].lon) < 1e-6);
    }
}

void LogFileParserTest::_gpsPathULogVehicleGnssTest()
{
    // PX4 logs vehicle_gnss with the selected receiver's sensor_gnss sample nested under 'receiver'.
    // vehicle_global_position is intentionally absent to confirm fallback.
    struct Sample
    {
        double lat;
        double lon;
    };

    static const Sample samples[] = {
        {47.397742, 8.545594},
        {47.397800, 8.545700},
        {47.397900, 8.545800},
    };

    const QByteArray bytes = buildULog(
        [](ulog_cpp::Writer& w) {
            w.messageFormat(ulog_cpp::MessageFormat{
                "sensor_gnss",
                {ulog_cpp::Field{"uint64_t", "timestamp"}, ulog_cpp::Field{"double", "latitude"},
                 ulog_cpp::Field{"double", "longitude"}}});
            w.messageFormat(ulog_cpp::MessageFormat{
                "vehicle_gnss",
                {ulog_cpp::Field{"uint64_t", "timestamp"}, ulog_cpp::Field{"sensor_gnss", "receiver"}}});
        },
        [](ulog_cpp::Writer& w) {
            w.addLoggedMessage(ulog_cpp::AddLoggedMessage{0, 1, "vehicle_gnss"});
            uint64_t ts = 500000ULL;
            for (const auto& s : samples) {
                w.data(ulog_cpp::Data{1, makePayloadTimestampNested(ts, makePayload64DoubleDouble(ts, s.lat, s.lon))});
                ts += 500000ULL;
            }
        });

    QTemporaryFile tmp;
    tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/logtest_XXXXXX.ulg"));
    QVERIFY(writeTempFile(tmp, bytes));

    LogFileParser parser;
    QVERIFY(parser.parseFile(tmp.fileName()));
    QVERIFY(parser.parseComplete());

    const QVariantList path = parser.gpsPath();
    QCOMPARE(path.size(), static_cast<int>(std::size(samples)));

    for (int i = 0; i < path.size(); i++) {
        const QGeoCoordinate coord = path[i].value<QGeoCoordinate>();
        QVERIFY(qAbs(coord.latitude() - samples[i].lat) < 1e-6);
        QVERIFY(qAbs(coord.longitude() - samples[i].lon) < 1e-6);
    }
}

void LogFileParserTest::_gpsPathAPMDataFlashPOSTest()
{
    // Build a minimal DataFlash .bin with a POS message (format QLL).
    // 'L' type: int32 stored, value = raw / 1e7 (degrees).
    struct Sample { double lat; double lon; };
    static const Sample samples[] = {
        { -35.363261, 149.165230 },
        { -35.363100, 149.165400 },
        { -35.362900, 149.165600 },
    };

    QByteArray bytes;
    // FMT for POS: type=155, length= 3(hdr)+8(Q)+4(L)+4(L)=19, name="POS", format="QLL"
    appendBinMessage(bytes, 128, makeFmtPayloadStr(155, 19, "POS", "QLL", "TimeUS,Lat,Lng"));

    uint64_t ts = 1000000ULL;
    for (const auto &s : samples) {
        appendBinMessage(bytes, 155, makePOSPayload(ts, s.lat, s.lon));
        ts += 1000000ULL;
    }

    QTemporaryFile tmp;
    tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/logtest_XXXXXX.bin"));
    QVERIFY(writeTempFile(tmp, bytes));

    LogFileParser parser;
    QVERIFY(parser.parseFile(tmp.fileName()));
    QVERIFY(parser.parseComplete());

    const QVariantList path = parser.gpsPath();
    QCOMPARE(path.size(), static_cast<int>(std::size(samples)));

    for (int i = 0; i < path.size(); i++) {
        const QGeoCoordinate coord = path[i].value<QGeoCoordinate>();
        // 'L' precision is 1e-7 degrees; allow a small rounding tolerance
        QVERIFY(qAbs(coord.latitude() - samples[i].lat) < 1e-6);
        QVERIFY(qAbs(coord.longitude() - samples[i].lon) < 1e-6);
    }
}

void LogFileParserTest::_gpsPathAPMDataFlashMultiInstanceTest()
{
    QByteArray bytes;
    DataFlashTestLog::appendGpsFormat(bytes);

    // Instance 0 never gets a 3D fix, so the path must come from instance 1
    for (int i = 0; i < 3; i++) {
        const uint64_t timeUs = static_cast<uint64_t>(i + 1) * 1000000ULL;
        DataFlashTestLog::appendGps(bytes, timeUs, 0, 1, QGeoCoordinate(10.0, 20.0, 584.0 + i));
        DataFlashTestLog::appendGps(bytes, timeUs, 1, 3, QGeoCoordinate(-35.0 + (i * 0.001), 149.0, 584.0 + i));
    }

    QTemporaryFile tmp;
    tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/logtest_XXXXXX.bin"));
    QVERIFY(writeTempFile(tmp, bytes));

    LogFileParser parser;
    QVERIFY(parser.parseFile(tmp.fileName()));
    QVERIFY(parser.parseComplete());

    const QVariantList path = parser.gpsPath();
    QCOMPARE(path.size(), 3);
    for (int i = 0; i < path.size(); i++) {
        const QGeoCoordinate coord = path[i].value<QGeoCoordinate>();
        QVERIFY(qAbs(coord.latitude() - (-35.0 + (i * 0.001))) < 1e-6);
        QVERIFY(qAbs(coord.longitude() - 149.0) < 1e-6);
        QCOMPARE(coord.altitude(), 584.0 + i);
    }
    QCOMPARE(parser.gpsAltitudeFieldName(), QStringLiteral("GPS[1].Alt"));

    // Nearest sample in time (samples are at 1, 2 and 3 seconds), with its altitude
    const QGeoCoordinate nearest = parser.gpsCoordAt(2.4);
    QVERIFY(qAbs(nearest.latitude() - (-35.0 + 0.001)) < 1e-6);
    QCOMPARE(nearest.altitude(), 585.0);
}

namespace {

// The path of the ground point test logs: one point a second, from 1 second
const QList<QGeoCoordinate> groundPointLogPath = {
    QGeoCoordinate(47.3977, 8.5455, 100.0),
    QGeoCoordinate(47.3978, 8.5456, 110.0),
    QGeoCoordinate(47.3979, 8.5457, 120.0),
    QGeoCoordinate(47.3980, 8.5458, 130.0),
};

uint64_t microseconds(double seconds)
{
    return static_cast<uint64_t>(seconds * 1.0e6);
}

// What a ground point test log has for the altitude of its path
enum class PathAltitude
{
    Finite,
    None,
    NotANumberAtThirdPoint,
};

// A PX4 log of groundPointLogPath, with the land detector at states: (seconds, landed)
QByteArray buildGroundPointULog(bool landDetector, const QList<QPointF>& states, PathAltitude altitudes)
{
    const bool pathAltitude = altitudes != PathAltitude::None;
    return buildULog(
        [pathAltitude](ulog_cpp::Writer& w) {
            std::vector<ulog_cpp::Field> positionFields = {ulog_cpp::Field{"uint64_t", "timestamp"},
                                                           ulog_cpp::Field{"double", "lat"},
                                                           ulog_cpp::Field{"double", "lon"}};
            if (pathAltitude) {
                positionFields.push_back(ulog_cpp::Field{"float", "alt"});
            }
            w.messageFormat(ulog_cpp::MessageFormat{"vehicle_global_position", positionFields});
            w.messageFormat(
                ulog_cpp::MessageFormat{"vehicle_land_detected",
                                        {ulog_cpp::Field{"uint64_t", "timestamp"}, ulog_cpp::Field{"bool", "landed"}}});
        },
        [&](ulog_cpp::Writer& w) {
            w.addLoggedMessage(ulog_cpp::AddLoggedMessage{0, 1, "vehicle_global_position"});
            for (qsizetype i = 0; i < groundPointLogPath.size(); i++) {
                const QGeoCoordinate& point = groundPointLogPath[i];
                std::vector<uint8_t> payload =
                    makePayload64DoubleDouble(microseconds(i + 1), point.latitude(), point.longitude());
                if (pathAltitude) {
                    const bool notANumber = (altitudes == PathAltitude::NotANumberAtThirdPoint) && (i == 2);
                    const float altitude = notANumber ? qQNaN() : static_cast<float>(point.altitude());
                    payload.resize(payload.size() + sizeof(altitude));
                    memcpy(payload.data() + 24, &altitude, sizeof(altitude));
                }
                w.data(ulog_cpp::Data{1, payload});
            }
            if (landDetector) {
                w.addLoggedMessage(ulog_cpp::AddLoggedMessage{0, 2, "vehicle_land_detected"});
                for (const QPointF& state : states) {
                    std::vector<uint8_t> payload(9);
                    const uint64_t timeUs = microseconds(state.x());
                    memcpy(payload.data(), &timeUs, 8);
                    payload[8] = static_cast<uint8_t>(state.y());
                    w.data(ulog_cpp::Data{2, payload});
                }
            }
        });
}

// An ArduPilot log of groundPointLogPath. stateSource is the message with states: "EV" (seconds, event id), "EV.Event"
// (the same with the event id in a column named Event) or "STAT" (seconds, isFlying). Any other is the firmware name
// of the log's version message, with no states.
QByteArray buildGroundPointDataFlashLog(const QString& stateSource, const QList<QPointF>& states)
{
    constexpr uint8_t kPosType = 155;
    constexpr uint8_t kEventType = 160;
    constexpr uint8_t kStatusType = 161;
    constexpr uint8_t kTextType = 162;
    const bool eventColumn = stateSource == QStringLiteral("EV.Event");
    const bool events = eventColumn || (stateSource == QStringLiteral("EV"));
    const bool status = stateSource == QStringLiteral("STAT");

    QByteArray bytes;
    // POS: Q(TimeUS) + L(Lat) + L(Lng) + f(Alt) = 20 byte payload
    appendBinMessage(bytes, 128, makeFmtPayloadStr(kPosType, 23, "POS", "QLLf", "TimeUS,Lat,Lng,Alt"));
    // EV and STAT: Q(TimeUS) + B = 9 byte payload
    appendBinMessage(bytes, 128,
                     makeFmtPayloadStr(kEventType, 12, "EV", "QB", eventColumn ? "TimeUS,Event" : "TimeUS,Id"));
    appendBinMessage(bytes, 128, makeFmtPayloadStr(kStatusType, 12, "STAT", "QB", "TimeUS,isFlying"));
    // MSG: Q(TimeUS) + Z(Message, 64 chars) = 72 byte payload
    appendBinMessage(bytes, 128, makeFmtPayloadStr(kTextType, 75, "MSG", "QZ", "TimeUS,Message"));

    if (!events && !status) {
        QByteArray payload(72, '\0');
        const uint64_t timeUs = microseconds(0.5);
        const QByteArray version = stateSource.toLatin1() + " V4.5.0";
        memcpy(payload.data(), &timeUs, 8);
        memcpy(payload.data() + 8, version.constData(), qMin<qsizetype>(64, version.size()));
        appendBinMessage(bytes, kTextType, payload);
    }
    for (qsizetype i = 0; i < groundPointLogPath.size(); i++) {
        const QGeoCoordinate& point = groundPointLogPath[i];
        QByteArray payload = makePOSPayload(microseconds(i + 1), point.latitude(), point.longitude());
        const float altitude = static_cast<float>(point.altitude());
        payload.append(reinterpret_cast<const char*>(&altitude), sizeof(altitude));
        appendBinMessage(bytes, kPosType, payload);
    }
    for (const QPointF& state : states) {
        QByteArray payload(9, '\0');
        const uint64_t timeUs = microseconds(state.x());
        memcpy(payload.data(), &timeUs, 8);
        payload[8] = static_cast<char>(state.y());
        appendBinMessage(bytes, events ? kEventType : kStatusType, payload);
    }
    return bytes;
}

}  // namespace

void LogFileParserTest::_gpsGroundPointIsFirstPointLoggedOnGround_data()
{
    QTest::addColumn<QString>("stateSource");    // what the log records the ground state with
    QTest::addColumn<QList<QPointF>>("states");  // (seconds, value) of that source
    QTest::addColumn<PathAltitude>("pathAltitude");
    QTest::addColumn<int>("expectedPathIndex");  // -1: the log does not say the vehicle was on the ground

    // The path points are at 1, 2, 3 and 4 seconds
    constexpr double kLandComplete = 18;
    constexpr double kNotLanded = 28;
    constexpr double kArmed = 10;
    const QString px4 = QStringLiteral("vehicle_land_detected");
    const QString copter = QStringLiteral("EV");
    const QString plane = QStringLiteral("STAT");

    QTest::newRow("PX4 landed at log start") << px4 << QList<QPointF>{{0.5, 1}, {2.5, 0}} << PathAltitude::Finite << 0;
    QTest::newRow("PX4 lands after starting in the air")
        << px4 << QList<QPointF>{{0.5, 0}, {2.5, 1}} << PathAltitude::Finite << 2;
    QTest::newRow("PX4 never landed") << px4 << QList<QPointF>{{0.5, 0}} << PathAltitude::Finite << -1;
    QTest::newRow("PX4 without land detector") << QString() << QList<QPointF>{} << PathAltitude::Finite << -1;
    // A point without altitude cannot be put on the terrain
    QTest::newRow("PX4 landed, path without altitude") << px4 << QList<QPointF>{{0.5, 1}} << PathAltitude::None << -1;
    // All points or none: one altitude which is not a number leaves the path without any
    QTest::newRow("PX4 landed, one altitude not a number")
        << px4 << QList<QPointF>{{0.5, 1}} << PathAltitude::NotANumberAtThirdPoint << -1;
    // ArduCopter logs the changes only: it was landed before a Not Landed event
    QTest::newRow("Copter takes off") << copter << QList<QPointF>{{2.5, kNotLanded}} << PathAltitude::Finite << 0;
    // The event id column can also be named Event
    QTest::newRow("Copter takes off, Event column")
        << QStringLiteral("EV.Event") << QList<QPointF>{{2.5, kNotLanded}} << PathAltitude::Finite << 0;
    QTest::newRow("Copter lands after starting in the air")
        << copter << QList<QPointF>{{2.5, kLandComplete}} << PathAltitude::Finite << 2;
    QTest::newRow("Copter without land events")
        << copter << QList<QPointF>{{0.5, kArmed}} << PathAltitude::Finite << -1;
    QTest::newRow("Plane on the ground at log start")
        << plane << QList<QPointF>{{0.5, 0}, {2.5, 1}} << PathAltitude::Finite << 0;
    QTest::newRow("Plane flying throughout") << plane << QList<QPointF>{{0.5, 1}} << PathAltitude::Finite << -1;
    // A rover never leaves the ground, and its log has nothing to say so
    QTest::newRow("Rover") << QStringLiteral("ArduRover") << QList<QPointF>{} << PathAltitude::Finite << 0;
    QTest::newRow("Copter without ground state")
        << QStringLiteral("ArduCopter") << QList<QPointF>{} << PathAltitude::Finite << -1;
}

void LogFileParserTest::_gpsGroundPointIsFirstPointLoggedOnGround()
{
    QFETCH(QString, stateSource);
    QFETCH(QList<QPointF>, states);
    QFETCH(PathAltitude, pathAltitude);
    QFETCH(int, expectedPathIndex);

    const bool ulog = stateSource.isEmpty() || (stateSource == QStringLiteral("vehicle_land_detected"));
    const QByteArray bytes = ulog ? buildGroundPointULog(!stateSource.isEmpty(), states, pathAltitude)
                                  : buildGroundPointDataFlashLog(stateSource, states);

    QTemporaryFile tmp;
    tmp.setFileTemplate(QDir::tempPath() +
                        (ulog ? QStringLiteral("/logtest_XXXXXX.ulg") : QStringLiteral("/logtest_XXXXXX.bin")));
    QVERIFY(writeTempFile(tmp, bytes));

    LogFileParser parser;
    QVERIFY(parser.parseFile(tmp.fileName()));
    const QVariantList path = parser.gpsPath();
    QCOMPARE(path.size(), groundPointLogPath.size());
    for (const QVariant& point : path) {
        QCOMPARE(std::isfinite(point.value<QGeoCoordinate>().altitude()), pathAltitude == PathAltitude::Finite);
    }

    const QGeoCoordinate groundPoint = parser.gpsGroundPoint();
    if (expectedPathIndex < 0) {
        QVERIFY2(!groundPoint.isValid(), qPrintable(groundPoint.toString()));
        return;
    }
    QVERIFY(groundPoint.isValid());
    QVERIFY(groundPoint.distanceTo(groundPointLogPath[expectedPathIndex]) < 1.0);
    QCOMPARE(groundPoint.altitude(), groundPointLogPath[expectedPathIndex].altitude());
}

void LogFileParserTest::_gpsGroundPointIsOfLastParsedLog()
{
    QTemporaryFile landedLog;
    landedLog.setFileTemplate(QDir::tempPath() + QStringLiteral("/logtest_XXXXXX.ulg"));
    QVERIFY(writeTempFile(landedLog, buildGroundPointULog(true, {{0.5, 1}}, PathAltitude::Finite)));

    // No position topic at all
    QTemporaryFile pathlessLog;
    pathlessLog.setFileTemplate(QDir::tempPath() + QStringLiteral("/logtest_XXXXXX.ulg"));
    QVERIFY(writeTempFile(pathlessLog,
                          buildULog(
                              [](ulog_cpp::Writer& w) {
                                  w.messageFormat(ulog_cpp::MessageFormat{
                                      "sensor_combined",
                                      {ulog_cpp::Field{"uint64_t", "timestamp"}, ulog_cpp::Field{"float", "gyro"}}});
                              },
                              [](ulog_cpp::Writer& w) {
                                  w.addLoggedMessage(ulog_cpp::AddLoggedMessage{0, 1, "sensor_combined"});
                                  w.data(ulog_cpp::Data{1, makePayload64Float(500000ULL, 0.1f)});
                              })));

    LogFileParser parser;
    QVERIFY(parser.parseFile(landedLog.fileName()));
    QVERIFY(!parser.gpsPath().isEmpty());
    QVERIFY(parser.gpsGroundPoint().isValid());

    // Parsing a new log resets what the previous one cached
    QVERIFY(parser.parseFile(pathlessLog.fileName()));
    QVERIFY(parser.gpsPath().isEmpty());
    QVERIFY(!parser.gpsGroundPoint().isValid());
}

void LogFileParserTest::_parseDataFlashMultiInstanceTest()
{
    QByteArray bytes;
    // IMU/BARO: Q(TimeUS) + B(I) + f = 13 byte payload
    appendBinMessage(bytes, 128, makeFmtPayloadStr(150, 16, "IMU", "QBf", "TimeUS,I,GyrX"));
    appendBinMessage(bytes, 128, makeFmtPayloadStr(151, 16, "BARO", "QBf", "TimeUS,I,Alt"));
    appendBinMessage(bytes, 128, makeFmtPayloadStr(177, 44, "FMTU", "QBNN", "TimeUS,FmtType,UnitIds,MultIds"));

    for (const uint8_t fmtType : {uint8_t(150), uint8_t(151)}) {
        QByteArray fmtu(41, '\0');
        fmtu[8] = static_cast<char>(fmtType);
        memcpy(fmtu.data() + 9, "s#E", 3);
        memcpy(fmtu.data() + 25, "F-0", 3);
        appendBinMessage(bytes, 177, fmtu);
    }

    const auto makeRecord = [](int i, uint8_t instance, float value) {
        QByteArray payload(13, '\0');
        const uint64_t timeUs = static_cast<uint64_t>(i + 1) * 1000000ULL;
        memcpy(payload.data(), &timeUs, 8);
        payload[8] = static_cast<char>(instance);
        memcpy(payload.data() + 9, &value, 4);
        return payload;
    };
    for (int i = 0; i < 3; i++) {
        appendBinMessage(bytes, 150, makeRecord(i, 0, 1.0f));
        appendBinMessage(bytes, 150, makeRecord(i, 1, 2.0f));
        appendBinMessage(bytes, 151, makeRecord(i, 0, 3.0f));
    }

    QTemporaryFile tmp;
    tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/logtest_XXXXXX.bin"));
    QVERIFY(writeTempFile(tmp, bytes));

    LogFileParser parser;
    QVERIFY(parser.parseFile(tmp.fileName()));
    QVERIFY(parser.parseComplete());

    QVERIFY(parser.availableFields().contains(QStringLiteral("IMU[0].GyrX")));
    QVERIFY(parser.availableFields().contains(QStringLiteral("IMU[1].GyrX")));
    QVERIFY(!parser.availableFields().contains(QStringLiteral("IMU.GyrX")));
    QVERIFY(!parser.availableFields().contains(QStringLiteral("IMU[0].I")));
    QVERIFY(!parser.availableFields().contains(QStringLiteral("IMU[1].I")));

    QVERIFY(parser.availableFields().contains(QStringLiteral("BARO.Alt")));
    QVERIFY(!parser.availableFields().contains(QStringLiteral("BARO[0].Alt")));
    QVERIFY(!parser.availableFields().contains(QStringLiteral("BARO.I")));
    QCOMPARE(parser.fieldSamples(QStringLiteral("BARO.Alt")).size(), 3);

    const QVariantList instance0 = parser.fieldSamples(QStringLiteral("IMU[0].GyrX"));
    const QVariantList instance1 = parser.fieldSamples(QStringLiteral("IMU[1].GyrX"));
    QCOMPARE(instance0.size(), 3);
    QCOMPARE(instance1.size(), 3);
    for (const QVariant& v : instance0) {
        QCOMPARE(v.toPointF().y(), 1.0);
    }
    for (const QVariant& v : instance1) {
        QCOMPARE(v.toPointF().y(), 2.0);
    }
}

void LogFileParserTest::_startTimeAPMFromGwkGmsTest()
{
    // GPS week 2243, GMS=18000 ms (18 s), boot at TimeUS=0.
    // gpsSecs = 315964800 + 2243*604800 + 18 = 1,672,531,218
    // leapSecondsGPS(2023, 1) = 37-19 = 18  →  utcSecs = 1,672,531,200
    // startMs = (1,672,531,200 - 0) * 1000  →  2023-01-01 00:00:00 UTC
    QByteArray bytes;
    appendBinMessage(bytes, 128, makeFmtPayloadStr(153, 17, "GPS", "QHI", "TimeUS,GWk,GMS"));
    appendBinMessage(bytes, 153, makeGPSBinPayload(0ULL, uint16_t(2243), uint32_t(18000)));

    QTemporaryFile tmp;
    tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/logtest_XXXXXX.bin"));
    QVERIFY(writeTempFile(tmp, bytes));

    LogFileParser parser;
    QVERIFY(parser.parseFile(tmp.fileName()));

    const QDateTime startTime = parser.startTime();
    QVERIFY(!startTime.isNull());
    const QDateTime expected = QDateTime(QDate(2023, 1, 1), QTime(0, 0, 0), QTimeZone::utc());
    QCOMPARE(startTime.toMSecsSinceEpoch(), expected.toMSecsSinceEpoch());
}

void LogFileParserTest::_startTimeAPMInvalidGwkTest()
{
    // GWk=500 is below the > 2000 guard; startTime must remain null.
    QByteArray bytes;
    appendBinMessage(bytes, 128, makeFmtPayloadStr(153, 17, "GPS", "QHI", "TimeUS,GWk,GMS"));
    appendBinMessage(bytes, 153, makeGPSBinPayload(0ULL, uint16_t(500), uint32_t(18000)));

    QTemporaryFile tmp;
    tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/logtest_XXXXXX.bin"));
    QVERIFY(writeTempFile(tmp, bytes));

    LogFileParser parser;
    QVERIFY(parser.parseFile(tmp.fileName()));
    QVERIFY(parser.startTime().isNull());
}

void LogFileParserTest::_startTimePX4FromSensorGpsTest()
{
    // sensor_gps: timestamp=2,000,000 µs, time_utc_usec=1,672,531,202,000,000 µs.
    // startMs = (1,672,531,202,000,000 - 2,000,000) / 1000 = 1,672,531,200,000
    // Expected startTime: 2023-01-01 00:00:00 UTC.
    const QByteArray bytes = buildULog(
        [](ulog_cpp::Writer &w) {
            w.messageFormat(ulog_cpp::MessageFormat{
                "sensor_gps",
                {ulog_cpp::Field{"uint64_t", "timestamp"},
                 ulog_cpp::Field{"uint64_t", "time_utc_usec"}}
            });
        },
        [](ulog_cpp::Writer &w) {
            w.addLoggedMessage(ulog_cpp::AddLoggedMessage{0, 1, "sensor_gps"});
            w.data(ulog_cpp::Data{1, makePayloadUint64Uint64(2000000ULL, 1672531202000000ULL)});
        });

    QTemporaryFile tmp;
    tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/logtest_XXXXXX.ulg"));
    QVERIFY(writeTempFile(tmp, bytes));

    LogFileParser parser;
    QVERIFY(parser.parseFile(tmp.fileName()));

    const QDateTime startTime = parser.startTime();
    QVERIFY(!startTime.isNull());
    const QDateTime expected = QDateTime(QDate(2023, 1, 1), QTime(0, 0, 0), QTimeZone::utc());
    QCOMPARE(startTime.toMSecsSinceEpoch(), expected.toMSecsSinceEpoch());
}

void LogFileParserTest::_startTimePX4FromVehicleGnssTest()
{
    // vehicle_gnss nests time_utc_usec under 'receiver'. The outer timestamp is the later publish time
    // from the sensors module, so the start time must use receiver.timestamp.
    const QByteArray bytes = buildULog(
        [](ulog_cpp::Writer& w) {
            w.messageFormat(ulog_cpp::MessageFormat{
                "sensor_gnss",
                {ulog_cpp::Field{"uint64_t", "timestamp"}, ulog_cpp::Field{"uint64_t", "time_utc_usec"}}});
            w.messageFormat(ulog_cpp::MessageFormat{
                "vehicle_gnss",
                {ulog_cpp::Field{"uint64_t", "timestamp"}, ulog_cpp::Field{"sensor_gnss", "receiver"}}});
        },
        [](ulog_cpp::Writer& w) {
            w.addLoggedMessage(ulog_cpp::AddLoggedMessage{0, 1, "vehicle_gnss"});
            w.data(ulog_cpp::Data{
                1, makePayloadTimestampNested(2005000ULL, makePayloadUint64Uint64(2000000ULL, 1672531202000000ULL))});
        });

    QTemporaryFile tmp;
    tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/logtest_XXXXXX.ulg"));
    QVERIFY(writeTempFile(tmp, bytes));

    LogFileParser parser;
    QVERIFY(parser.parseFile(tmp.fileName()));

    const QDateTime startTime = parser.startTime();
    QVERIFY(!startTime.isNull());
    const QDateTime expected = QDateTime(QDate(2023, 1, 1), QTime(0, 0, 0), QTimeZone::utc());
    QCOMPARE(startTime.toMSecsSinceEpoch(), expected.toMSecsSinceEpoch());
}

void LogFileParserTest::_startTimePX4ZeroUtcTest()
{
    // time_utc_usec=0 means no GPS fix; startTime must remain null.
    const QByteArray bytes = buildULog(
        [](ulog_cpp::Writer &w) {
            w.messageFormat(ulog_cpp::MessageFormat{
                "sensor_gps",
                {ulog_cpp::Field{"uint64_t", "timestamp"},
                 ulog_cpp::Field{"uint64_t", "time_utc_usec"}}
            });
        },
        [](ulog_cpp::Writer &w) {
            w.addLoggedMessage(ulog_cpp::AddLoggedMessage{0, 1, "sensor_gps"});
            w.data(ulog_cpp::Data{1, makePayloadUint64Uint64(1000000ULL, 0ULL)});
        });

    QTemporaryFile tmp;
    tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/logtest_XXXXXX.ulg"));
    QVERIFY(writeTempFile(tmp, bytes));

    LogFileParser parser;
    QVERIFY(parser.parseFile(tmp.fileName()));
    QVERIFY(parser.startTime().isNull());
}

void LogFileParserTest::_startTimeClearedOnResetTest()
{
    // Parse a ULog with a valid GPS fix, then verify clear() resets startTime.
    const QByteArray bytes = buildULog(
        [](ulog_cpp::Writer &w) {
            w.messageFormat(ulog_cpp::MessageFormat{
                "sensor_gps",
                {ulog_cpp::Field{"uint64_t", "timestamp"},
                 ulog_cpp::Field{"uint64_t", "time_utc_usec"}}
            });
        },
        [](ulog_cpp::Writer &w) {
            w.addLoggedMessage(ulog_cpp::AddLoggedMessage{0, 1, "sensor_gps"});
            w.data(ulog_cpp::Data{1, makePayloadUint64Uint64(2000000ULL, 1672531202000000ULL)});
        });

    QTemporaryFile tmp;
    tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/logtest_XXXXXX.ulg"));
    QVERIFY(writeTempFile(tmp, bytes));

    LogFileParser parser;
    QVERIFY(parser.parseFile(tmp.fileName()));
    QVERIFY(!parser.startTime().isNull());

    parser.clear();
    QVERIFY(parser.startTime().isNull());
}

// ============================================================================
// Progress reporting tests
// ============================================================================

void LogFileParserTest::_parseProgressULogTest()
{
    // Build a ULog with enough data so the 64 KB chunk loop fires at least once.
    // ~100 KB of float samples: 8000 messages × 12 bytes each ≈ 96 KB.
    const QByteArray bytes = buildULog(
        [](ulog_cpp::Writer &w) {
            w.messageFormat(ulog_cpp::MessageFormat{
                "sens",
                {ulog_cpp::Field{"uint64_t", "timestamp"},
                 ulog_cpp::Field{"float", "val"}}
            });
        },
        [](ulog_cpp::Writer &w) {
            w.addLoggedMessage(ulog_cpp::AddLoggedMessage{0, 1, "sens"});
            for (int i = 0; i < 8000; ++i) {
                w.data(ulog_cpp::Data{1, makePayload64Float(static_cast<uint64_t>(i) * 1000ULL, static_cast<float>(i))});
            }
        });

    QTemporaryFile tmp;
    tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/logtest_XXXXXX.ulg"));
    QVERIFY(writeTempFile(tmp, bytes));

    QList<float> progressValues;
    QVERIFY(ULogParser::parseFile(tmp.fileName(), [&](float v) {
        progressValues.append(v);
    }).ok);

    // Must have fired at least once (file > 64 KB)
    QVERIFY(!progressValues.isEmpty());

    // All values in (0, 1]
    for (float v : progressValues) {
        QVERIFY(v > 0.f);
        QVERIFY(v <= 1.f);
    }

    // Monotonically non-decreasing
    for (int i = 1; i < progressValues.size(); ++i) {
        QVERIFY(progressValues[i] >= progressValues[i - 1]);
    }

    // Final value must be exactly 1.0 (chunk loop always reaches fileSize)
    QCOMPARE(progressValues.last(), 1.f);
}

void LogFileParserTest::_parseProgressDataFlashTest()
{
    // Build a DataFlash log with >1000 messages to trigger the progress callback.
    auto makeFmt = [](uint8_t type, uint8_t len, const char *name,
                      const char *fmt, const char *cols) -> QByteArray {
        QByteArray p(86, '\0');
        p[0] = static_cast<char>(type);
        p[1] = static_cast<char>(len);
        memcpy(p.data() + 2,  name, qMin<int>(4,  static_cast<int>(strlen(name))));
        memcpy(p.data() + 6,  fmt,  qMin<int>(16, static_cast<int>(strlen(fmt))));
        memcpy(p.data() + 22, cols, qMin<int>(64, static_cast<int>(strlen(cols))));
        return p;
    };
    auto appendMsg = [](QByteArray &b, uint8_t type, const QByteArray &payload) {
        b.append(static_cast<char>(0xA3));
        b.append(static_cast<char>(0x95));
        b.append(static_cast<char>(type));
        b.append(payload);
    };

    QByteArray bytes;
    // FMT: type 150, total length 12 = 3-byte header + 9-byte payload (QB)
    appendMsg(bytes, 128, makeFmt(150, 12, "SMPL", "Qb", "TimeUS,V"));

    // Append 2000 SMPL messages (crosses the 1000-message threshold twice)
    for (int i = 0; i < 2000; ++i) {
        QByteArray payload(9, '\0');
        uint64_t ts = static_cast<uint64_t>(i) * 1000ULL;
        memcpy(payload.data(), &ts, 8);
        payload[8] = static_cast<char>(i & 0xFF);
        appendMsg(bytes, 150, payload);
    }

    QTemporaryFile tmp;
    tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/logtest_XXXXXX.bin"));
    QVERIFY(writeTempFile(tmp, bytes));

    QList<float> progressValues;
    QVERIFY(DataFlashParser::parseFile(tmp.fileName(), [&](float v) {
        progressValues.append(v);
    }).ok);

    // Must have fired at least twice (2000 messages / 1000 per callback = 2)
    QVERIFY(progressValues.size() >= 2);

    // All values in (0, 1]
    for (float v : progressValues) {
        QVERIFY(v > 0.f);
        QVERIFY(v <= 1.f);
    }

    // Monotonically non-decreasing
    for (int i = 1; i < progressValues.size(); ++i) {
        QVERIFY(progressValues[i] >= progressValues[i - 1]);
    }
}

void LogFileParserTest::_startParsingAsyncProgressTest()
{
    // Build a ULog file — same dataset as _parseProgressULogTest
    const QByteArray bytes = buildULog(
        [](ulog_cpp::Writer &w) {
            w.messageFormat(ulog_cpp::MessageFormat{
                "sens",
                {ulog_cpp::Field{"uint64_t", "timestamp"},
                 ulog_cpp::Field{"float", "val"}}
            });
        },
        [](ulog_cpp::Writer &w) {
            w.addLoggedMessage(ulog_cpp::AddLoggedMessage{0, 1, "sens"});
            for (int i = 0; i < 8000; ++i) {
                w.data(ulog_cpp::Data{1, makePayload64Float(static_cast<uint64_t>(i) * 1000ULL, static_cast<float>(i))});
            }
        });

    QTemporaryFile tmp;
    tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/logtest_XXXXXX.ulg"));
    QVERIFY(writeTempFile(tmp, bytes));

    LogFileParser parser;
    QSignalSpy progressSpy(&parser, &LogFileParser::parseProgressChanged);
    QSignalSpy parsingSpy (&parser, &LogFileParser::parsingChanged);
    QSignalSpy doneSpy    (&parser, &LogFileParser::parseFileFinished);

    // parsing must be true immediately after startParsingAsync returns
    parser.startParsingAsync(tmp.fileName());
    QCOMPARE(parser.parsing(), true);
    QCOMPARE(parser.parseProgress(), 0.f);

    // Wait for the async parse to complete (up to 10 seconds)
    QTRY_COMPARE_WITH_TIMEOUT(doneSpy.count(), 1, 10000);

    // parsing must be false after completion
    QCOMPARE(parser.parsing(), false);

    // parsed must be true
    QVERIFY(parser.parseComplete());

    // parseProgress signals must have fired and final value is 1.0
    QVERIFY(progressSpy.count() > 0);
    QCOMPARE(parser.parseProgress(), 1.f);

    // parsingChanged fired: true (on start) then false (on finish)
    QVERIFY(parsingSpy.count() >= 2);
}

void LogFileParserTest::_clearDuringAsyncParseTest()
{
    // Build a large ULog file so the background parse is still running when we call clear().
    const QByteArray bytes = buildULog(
        [](ulog_cpp::Writer &w) {
            w.messageFormat(ulog_cpp::MessageFormat{
                "sens",
                {ulog_cpp::Field{"uint64_t", "timestamp"},
                 ulog_cpp::Field{"float", "val"}}
            });
        },
        [](ulog_cpp::Writer &w) {
            w.addLoggedMessage(ulog_cpp::AddLoggedMessage{0, 1, "sens"});
            for (int i = 0; i < 50000; ++i) {
                w.data(ulog_cpp::Data{1, makePayload64Float(static_cast<uint64_t>(i) * 1000ULL, static_cast<float>(i))});
            }
        });

    QTemporaryFile tmp;
    tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/logtest_XXXXXX.ulg"));
    QVERIFY(writeTempFile(tmp, bytes));

    LogFileParser parser;
    QSignalSpy parsingSpy(&parser, &LogFileParser::parsingChanged);

    parser.startParsingAsync(tmp.fileName());
    QCOMPARE(parser.parsing(), true);

    // Cancel immediately — parsing() must go false synchronously.
    parser.clear();
    QCOMPARE(parser.parsing(), false);

    // parsingChanged must have fired at least once for the false transition.
    QVERIFY(parsingSpy.count() >= 1);

    // Wait for the cancelled worker to drain off the global pool, then flush its
    // queued finished-slot, instead of blindly sleeping for a fixed duration.
    QVERIFY(UnitTest::waitForCondition(
        [] { return QThreadPool::globalInstance()->activeThreadCount() == 0; }, TestTimeout::mediumMs(),
        QStringLiteral("global thread pool drained")));
    QCoreApplication::processEvents();

    // The cancelled result must NOT have been applied.
    QCOMPARE(parser.parsing(), false);
    QCOMPARE(parser.parseComplete(), false);
    QVERIFY(parser.availableFields().isEmpty());
}

UT_REGISTER_TEST(LogFileParserTest, TestLabel::Unit, TestLabel::AnalyzeView)
