#include "TunePlayerTest.h"

#include <chrono>
#include <cstring>
#include <utility>

#include <QtCore/QElapsedTimer>
#include <QtCore/QStringList>

#include "MMLTune.h"
#include "TunePlayer.h"
#include "TuneStream.h"

namespace {

constexpr TunePlayer::Source VEHICLE_1 = {.systemId = 1, .componentId = 1};
constexpr TunePlayer::Source VEHICLE_2 = {.systemId = 2, .componentId = 1};

/// Records what would be heard: the frequency of each started tune's first note, or "stop".
class RecordingTunePlayer : public TunePlayer
{
public:
    using TunePlayer::_outputFinished;

    QStringList takeEvents() { return std::exchange(_events, {}); }

    bool outputWorks = true;

    void setRepeatTimeout(std::chrono::milliseconds timeout) { _repeatTimeout = timeout; }

protected:
    bool _startOutput(const MMLTune& tune) override
    {
        _events.append(QString::number(qRound(tune.tones().front().frequency)));
        return outputWorks;
    }

    void _stopOutput() override { _events.append(QStringLiteral("stop")); }

private:
    QStringList _events;
};

QString describe(const MMLTune& tune)
{
    QStringList tones;
    for (const MMLTune::Tone& tone : tune.tones()) {
        tones.append(QStringLiteral("%1Hz/%2ms/%3").arg(qRound(tone.frequency)).arg(qRound(tone.duration * 1000.0)).arg(tone.volume, 0, 'f', 1));
    }
    if (tune.repeats()) {
        tones.append(QStringLiteral("repeat"));
    }
    return tones.join(' ');
}

}  // namespace

void TunePlayerTest::_tunesParsedAsArduPilotDoes_data()
{
    QTest::addColumn<QString>("tune");
    QTest::addColumn<QString>("expected");

    QTest::newRow("note and gap") << "A" << "1760Hz/438ms/1.0 0Hz/63ms/0.0";
    QTest::newRow("legato, lower case, spaces") << " m l a 2 " << "1760Hz/1000ms/1.0";
    QTest::newRow("staccato") << "MSA" << "1760Hz/375ms/1.0 0Hz/125ms/0.0";
    QTest::newRow("sharp and flat") << "MLA#B-" << "1865Hz/500ms/1.0 1865Hz/500ms/1.0";
    QTest::newRow("octaves are clamped") << "MLO9A>AO0<A" << "7040Hz/500ms/1.0 7040Hz/500ms/1.0 110Hz/500ms/1.0";
    QTest::newRow("dotted note and rest") << "MLA4..P4." << "1760Hz/875ms/1.0 0Hz/750ms/0.0";
    QTest::newRow("note number and tempo") << "MLT240L8N46" << "880Hz/125ms/1.0";
    QTest::newRow("note 0 rests for the current length") << "L8N0" << "0Hz/250ms/0.0";
    QTest::newRow("volume is clamped") << "MLV51AV999A" << "1760Hz/500ms/0.2 1760Hz/500ms/1.0";
    QTest::newRow("repeating") << "MLMBA" << "1760Hz/500ms/1.0 repeat";
    QTest::newRow("error ends the tune and its repeat") << "MLMBAXA" << "1760Hz/500ms/1.0";
    QTest::newRow("tempo out of range") << "MLAT31A" << "1760Hz/500ms/1.0";
    QTest::newRow("note out of range") << "N85A" << "";
    QTest::newRow("numbers saturate") << "N4294967297A" << "";
    QTest::newRow("truncated mode") << "AM" << "1760Hz/438ms/1.0 0Hz/63ms/0.0";
    QTest::newRow("empty") << "" << "";
}

void TunePlayerTest::_tunesParsedAsArduPilotDoes()
{
    QFETCH(const QString, tune);
    QFETCH(const QString, expected);

    QCOMPARE(describe(MMLTune::parse(tune.toStdString())), expected);
}

void TunePlayerTest::_streamSynthesisesTune()
{
    constexpr int sampleRate = 48000;
    // 0.5 s of 1760 Hz, then 0.5 s of silence
    TuneStream stream(MMLTune::parse("MLAP4"), sampleRate, 1);
    QVERIFY(stream.open(QIODevice::ReadOnly | QIODevice::Unbuffered));
    QVERIFY(!stream.atEnd());

    const QByteArray pcm = stream.readAll();
    QVERIFY(stream.atEnd());
    QCOMPARE(pcm.size(), sampleRate * 2);

    QList<qint16> samples(sampleRate);
    std::memcpy(samples.data(), pcm.constData(), static_cast<size_t>(pcm.size()));
    int risingEdges = 0;
    for (int i = 1; i < sampleRate; i++) {
        if ((samples[i - 1] <= 0) && (samples[i] > 0)) {
            risingEdges++;
        }
        if (i >= (sampleRate / 2)) {
            QCOMPARE(samples[i], 0);
        }
    }
    QVERIFY2(qAbs(risingEdges - 880) <= 1, qPrintable(QString::number(risingEdges)));
}

void TunePlayerTest::_streamFillsEveryChannel()
{
    TuneStream mono(MMLTune::parse("A"), 8000, 1);
    TuneStream stereo(MMLTune::parse("A"), 8000, 2);
    QVERIFY(mono.open(QIODevice::ReadOnly | QIODevice::Unbuffered));
    QVERIFY(stereo.open(QIODevice::ReadOnly | QIODevice::Unbuffered));
    QCOMPARE(stereo.bytesAvailable(), mono.bytesAvailable() * 2);

    const QByteArray monoPcm = mono.readAll();
    QByteArray expected;
    for (qsizetype i = 0; i < monoPcm.size(); i += 2) {
        expected += monoPcm.sliced(i, 2) + monoPcm.sliced(i, 2);
    }
    QCOMPARE(stereo.readAll(), expected);
    QVERIFY(stereo.atEnd());
}

void TunePlayerTest::_repeatingStreamNeverEnds()
{
    // 0.1 s long
    TuneStream stream(MMLTune::parse("MLMBT240L10A"), 8000, 1);
    QVERIFY(stream.open(QIODevice::ReadOnly | QIODevice::Unbuffered));

    const QByteArray first = stream.read(1600);
    QCOMPARE(first.size(), 1600);
    QCOMPARE(stream.read(1600), first);
    QVERIFY(!stream.atEnd());
}

void TunePlayerTest::_alarmSurvivesOtherVehiclesTunes()
{
    RecordingTunePlayer player;

    player.play(VEHICLE_1, "MBA");
    QCOMPARE(player.takeEvents(), QStringList({"1760"}));

    // Another vehicle can interrupt the alarm, but not end it
    player.play(VEHICLE_2, "");
    QCOMPARE(player.takeEvents(), QStringList());
    player.play(VEHICLE_2, "O3A");
    QCOMPARE(player.takeEvents(), QStringList({"stop", "880"}));
    player._outputFinished();
    QCOMPARE(player.takeEvents(), QStringList({"1760"}));

    player.play(VEHICLE_1, "");
    QCOMPARE(player.takeEvents(), QStringList({"stop"}));
}

void TunePlayerTest::_copiesOfATuneArePlayedOnce()
{
    RecordingTunePlayer player;

    // An alarm, and a copy of it from another link
    player.play(VEHICLE_1, "MBA");
    player.play(VEHICLE_1, "MBA");
    QCOMPARE(player.takeEvents(), QStringList({"1760"}));

    // A short tune, and a copy of it
    player.play(VEHICLE_1, "O3A");
    player.play(VEHICLE_1, "O3A");
    QCOMPARE(player.takeEvents(), QStringList({"stop", "880"}));

    // The same tune is played again once it can't be a copy. QTRY_VERIFY_WITH_TIMEOUT checks once more after it
    // succeeds, so this only sends the tune until it is played
    QStringList events;
    const auto playedAgain = [&player, &events]() {
        if (events.isEmpty()) {
            player.play(VEHICLE_1, "O3A");
            events = player.takeEvents();
        }
        return !events.isEmpty();
    };
    QTRY_VERIFY_WITH_TIMEOUT(playedAgain(), TestTimeout::mediumMs());
    QCOMPARE(events, QStringList({"stop", "880"}));

    // Another vehicle's copy is its own
    player.play(VEHICLE_2, "O3A");
    QCOMPARE(player.takeEvents(), QStringList({"stop", "880"}));
}

void TunePlayerTest::_alarmEndsUnlessSentAgain()
{
    RecordingTunePlayer player;
    player.setRepeatTimeout(std::chrono::milliseconds(300));
    QStringList events;
    QElapsedTimer elapsed;

    // An alarm sent again plays on
    player.play(VEHICLE_1, "MBA");
    elapsed.start();
    const auto alarmSentAgainFor = [&]() {
        player.play(VEHICLE_1, "MBA");
        events += player.takeEvents();
        return elapsed.elapsed() > 900;
    };
    QTRY_VERIFY_WITH_TIMEOUT(alarmSentAgainFor(), TestTimeout::mediumMs());
    QCOMPARE(events, QStringList({"1760"}));

    // Once it isn't sent again, it ends. QTRY_VERIFY_WITH_TIMEOUT checks once more after it succeeds
    events.clear();
    const auto stopped = [&]() {
        events += player.takeEvents();
        return !events.isEmpty();
    };
    QTRY_VERIFY_WITH_TIMEOUT(stopped(), TestTimeout::mediumMs());
    QCOMPARE(events, QStringList({"stop"}));

    // A tune which doesn't repeat plays out
    player.play(VEHICLE_2, "O3A");
    QCOMPARE(player.takeEvents(), QStringList({"880"}));
    elapsed.start();
    const auto waitedFor = [&]() {
        events += player.takeEvents();
        return elapsed.elapsed() > 900;
    };
    events.clear();
    QTRY_VERIFY_WITH_TIMEOUT(waitedFor(), TestTimeout::mediumMs());
    QCOMPARE(events, QStringList());
}

void TunePlayerTest::_removedVehicleStopsItsTunes()
{
    RecordingTunePlayer player;
    player.play(VEHICLE_1, "MBA");
    player.play(VEHICLE_2, "MBO3A");
    (void) player.takeEvents();

    player.stopSystem(VEHICLE_2.systemId);
    QCOMPARE(player.takeEvents(), QStringList({"stop", "1760"}));
    player.stopSystem(VEHICLE_1.systemId);
    QCOMPARE(player.takeEvents(), QStringList({"stop"}));
}

void TunePlayerTest::_failedOutputIsNotRetried()
{
    RecordingTunePlayer player;
    player.outputWorks = false;
    player.play(VEHICLE_1, "MBA");
    QCOMPARE(player.takeEvents(), QStringList({"1760"}));
    player.play(VEHICLE_2, "");
    QCOMPARE(player.takeEvents(), QStringList());
}

void TunePlayerTest::_disablingStopsTunes()
{
    RecordingTunePlayer player;
    player.play(VEHICLE_1, "MBA");
    player.play(VEHICLE_2, "O3A");
    (void) player.takeEvents();

    player.setEnabled(false);
    QCOMPARE(player.takeEvents(), QStringList({"stop"}));
    player.play(VEHICLE_1, "MBA");
    QCOMPARE(player.takeEvents(), QStringList());

    player.setEnabled(true);
    QCOMPARE(player.takeEvents(), QStringList());
    player.play(VEHICLE_1, "A");
    QCOMPARE(player.takeEvents(), QStringList({"1760"}));
}

UT_REGISTER_TEST(TunePlayerTest, TestLabel::Unit, TestLabel::Utilities)
