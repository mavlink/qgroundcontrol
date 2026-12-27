#include "CameraSettingsTest.h"

#include <QtCore/QSettings>

#include "CameraSettings.h"

void CameraSettingsTest::_photoCaptureSettingsMigration()
{
    const QList<QPair<QString, QVariant>> oldSettings = {
        {QStringLiteral("PhotoCaptureMode"), 1},
        {QStringLiteral("PhotoLapse"), 12.5},
        {QStringLiteral("PhotoLapseCount"), 7},
    };
    QSettings settings;
    for (const auto& [key, value] : oldSettings) {
        settings.setValue(key, value);
    }

    // Migration runs in the constructor. SettingsFacts ignore QSettings under unit tests,
    // so assert against the raw stored values rather than the facts.
    const CameraSettings cameraSettings;
    for (const auto& [key, value] : oldSettings) {
        QVERIFY2(!settings.contains(key), qPrintable(key));
    }
    settings.beginGroup(CameraSettings::settingsGroup);
    QCOMPARE(settings.value(CameraSettings::photoCaptureModeName).toInt(), 1);
    QCOMPARE(settings.value(CameraSettings::photoLapseName).toDouble(), 12.5);
    QCOMPARE(settings.value(CameraSettings::photoLapseCountName).toInt(), 7);
}

UT_REGISTER_TEST_LIGHTWEIGHT(CameraSettingsTest)
