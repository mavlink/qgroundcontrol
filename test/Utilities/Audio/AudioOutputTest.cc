#include "AudioOutputTest.h"

#include <QtCore/QScopeGuard>
#include <QtTextToSpeech/QTextToSpeech>

#include "AudioOutput.h"

void AudioOutputTest::_testSpokenReplacements()
{
    QString result = AudioOutput::_fixTextMessageForAudio(QStringLiteral("-10.5m, -10.5m. -10.5 m"));
    QCOMPARE(result, QStringLiteral("negative 10 point 5 meters, negative 10 point 5 meters. negative 10 point 5  meters"));
    result = AudioOutput::_fixTextMessageForAudio(QStringLiteral("-10m -10 m"));
    QCOMPARE(result, QStringLiteral("negative 10 meters negative 10  meters"));
    result = AudioOutput::_fixTextMessageForAudio(QStringLiteral("foo -10m -10 m bar"));
    QCOMPARE(result, QStringLiteral("foo negative 10 meters negative 10  meters bar"));
    result = AudioOutput::_fixTextMessageForAudio(QStringLiteral("-foom"));
    QCOMPARE(result, QStringLiteral("-foom"));
    // A hyphen joined to a preceding word or number is not a minus sign
    result = AudioOutput::_fixTextMessageForAudio(QStringLiteral("GPS-1"));
    QCOMPARE(result, QStringLiteral("G.P.S.-1"));
    result = AudioOutput::_fixTextMessageForAudio(QStringLiteral("1-2"));
    QCOMPARE(result, QStringLiteral("1-2"));
    result = AudioOutput::_fixTextMessageForAudio(QStringLiteral("(-5)"));
    QCOMPARE(result, QStringLiteral("(negative 5)"));
    // The M of a spelled acronym is not a unit
    result = AudioOutput::_fixTextMessageForAudio(QStringLiteral("3 msl"));
    QCOMPARE(result, QStringLiteral("3 M.S.L."));
    result = AudioOutput::_fixTextMessageForAudio(QStringLiteral("10 moo"));
    QCOMPARE(result, QStringLiteral("10 moo"));
    result = AudioOutput::_fixTextMessageForAudio(QStringLiteral("10moo"));
    QCOMPARE(result, QStringLiteral("10moo"));
    result = AudioOutput::_fixTextMessageForAudio(QStringLiteral("10ms"));
    QCOMPARE(result, QStringLiteral("10ms"));
    result = AudioOutput::_fixTextMessageForAudio(QStringLiteral("1000ms"));
    QCOMPARE(result, QStringLiteral("1 second"));
    result = AudioOutput::_fixTextMessageForAudio(QStringLiteral("1001ms"));
    QCOMPARE(result, QStringLiteral("1 second and 1 millisecond"));
}

// Issue 15110
void AudioOutputTest::_abbreviationsReplacedAtTokenBoundaries_data()
{
    QTest::addColumn<QString>("input");
    QTest::addColumn<QString>("expected");

    QTest::addRow("acronym spelled") << "GPS lost" << "G.P.S. lost";
    QTest::addRow("trailing colon") << "GPS: no fix" << "G.P.S.: no fix";
    QTest::addRow("parentheses") << "(GNSS)" << "(G.N.S.S.)";
    QTest::addRow("instance suffix") << "EKF3 IMU0 stopped" << "E.K.F. 3 I.M.U. 0 stopped";
    QTest::addRow("digit inside acronym") << "I2C fail" << "I.2.C. fail";
    QTest::addRow("mixed case expansion") << "PreArm: RC not found" << "pre arm: R.C. not found";
    QTest::addRow("expanded words") << "TKOFF CNT" << "takeoff count";
    QTest::addRow("lowercase acronym") << "gps lost" << "G.P.S. lost";
    QTest::addRow("lowercase instance suffix") << "imu0 stopped" << "I.M.U. 0 stopped";
    QTest::addRow("lowercase words untouched") << "you can see it" << "you can see it";
    QTest::addRow("CAN spoken as word") << "CAN1 node" << "CAN1 node";
    QTest::addRow("parameter name untouched") << "GPS_TYPE" << "GPS_TYPE";
    QTest::addRow("embedded in word untouched") << "GPSX lost" << "GPSX lost";
}

void AudioOutputTest::_abbreviationsReplacedAtTokenBoundaries()
{
    QFETCH(QString, input);
    QFETCH(QString, expected);

    QCOMPARE(AudioOutput::_replaceAbbreviations(input), expected);
}

void AudioOutputTest::_mutedOverridesVolume()
{
    if (!QTextToSpeech::availableEngines().contains(QStringLiteral("mock"))) {
        QSKIP("Qt's mock speech engine is not installed");
    }
    const auto restoreEngine = qScopeGuard([engine = AudioOutput::_requestedEngineName]() { AudioOutput::setEngineName(engine); });
    AudioOutput::setEngineName(QStringLiteral("mock"));

    AudioOutput audio;
    audio.init(50.0, false);
    QTRY_VERIFY(audio._initialized);
    QCOMPARE(audio._engine->volume(), 0.5);

    audio.setMuted(true);
    QCOMPARE(audio._engine->volume(), 0.0);
    audio.setVolume(80.0);
    QCOMPARE(audio._engine->volume(), 0.0);

    audio.setMuted(false);
    QCOMPARE(audio._engine->volume(), 0.8);
    audio.setVolume(150.0);
    QCOMPARE(audio._engine->volume(), 1.0);
}

#include "UnitTest.h"

UT_REGISTER_TEST(AudioOutputTest)
