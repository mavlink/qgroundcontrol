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

    // Migration runs in the constructor
    CameraSettings cameraSettings;
    for (const auto& [key, value] : oldSettings) {
        QVERIFY2(!settings.contains(key), qPrintable(key));
    }
    QCOMPARE(cameraSettings.photoCaptureMode()->rawValue().toInt(), 1);
    QCOMPARE(cameraSettings.photoLapse()->rawValue().toDouble(), 12.5);
    QCOMPARE(cameraSettings.photoLapseCount()->rawValue().toInt(), 7);
}

UT_REGISTER_TEST(CameraSettingsTest)
