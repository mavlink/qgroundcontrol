#include "VideoSettingsTest.h"

#include <algorithm>
#include <memory>

#include <QtCore/QSettings>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

#include "QmlFactory.h"
#include "QtVideoRecorder.h"
#include "VideoManager/VideoTestHelpers.h"
#include "VideoSettings.h"

namespace {

const QString kTestCamera = QStringLiteral("QGC Test Camera");
const QString kOtherTestCamera = QStringLiteral("QGC Other Test Camera");

// The control the settings page shows for videoSource.
constexpr const char* kVideoSourceComboBoxQml = R"QML(
import QGroundControl.FactControls

FactComboBox {
}
)QML";

}  // namespace

void VideoSettingsTest::_testDecoderSettingsShownWithBackendThatTakesThem()
{
    VideoSettings videoSettings;
    QVERIFY(!videoSettings.backendTakesDecoderSettings(VideoSettings::VideoBackendQtMultimedia));

    const QVariantList backends = videoSettings.videoBackend()->enumValues();
    const bool anyTakesThem =
        std::any_of(backends.cbegin(), backends.cend(), [&videoSettings](const QVariant& backend) { return videoSettings.backendTakesDecoderSettings(backend.toInt()); });
    QCOMPARE(videoSettings.forceVideoDecoder()->property("userVisible").toBool(), anyTakesThem);
}

void VideoSettingsTest::_videoFitEnumMatchesMetaData()
{
    VideoSettings videoSettings;
    const Fact* const videoFit = videoSettings.videoFit();
    // Nothing of the picture is cut off unless the user asks for it.
    QCOMPARE(videoFit->rawDefaultValue().toInt(), static_cast<int>(VideoSettings::VideoFitWholePicture));
    QCOMPARE(videoFit->enumStrings(), QStringList({QStringLiteral("Whole Picture"), QStringLiteral("Fill Window")}));
    const QVariantList values = videoFit->enumValues();
    QCOMPARE(values.size(), 2);
    QCOMPARE(values.at(0).toInt(), static_cast<int>(VideoSettings::VideoFitWholePicture));
    QCOMPARE(values.at(1).toInt(), static_cast<int>(VideoSettings::VideoFitFillWindow));
}

void VideoSettingsTest::_retiredVideoFitsShowWholePicture()
{
    // SettingsFacts ignore QSettings under unit tests, so assert against the stored values rather than the fact.
    QSettings settings;
    settings.beginGroup(VideoSettings::settingsGroup);
    const auto storedAfterStart = [&settings](int stored) {
        settings.setValue(VideoSettings::videoFitName, stored);
        const VideoSettings videoSettings;
        return settings.value(VideoSettings::videoFitName);
    };

    // Fit Width and Fit Height of older versions give way to the default. The choices still offered are kept.
    QVERIFY(!storedAfterStart(0).isValid());
    QVERIFY(!storedAfterStart(1).isValid());
    for (const int offered : {VideoSettings::VideoFitFillWindow, VideoSettings::VideoFitWholePicture}) {
        QCOMPARE(storedAfterStart(offered).toInt(), offered);
    }
    settings.remove(VideoSettings::videoFitName);
}

void VideoSettingsTest::_forcedAspectRatioLabelsAreTheirRatios()
{
    VideoSettings videoSettings;
    const Fact* const forcedAspectRatio = videoSettings.forcedAspectRatio();
    const QStringList labels = forcedAspectRatio->enumStrings();
    const QVariantList values = forcedAspectRatio->enumValues();
    QCOMPARE(labels.size(), values.size());
    QVERIFY(labels.size() > 1);
    QCOMPARE(labels.first(), QStringLiteral("Auto"));
    QCOMPARE(values.first().toInt(), static_cast<int>(VideoSettings::AspectRatioAuto));
    QCOMPARE(VideoSettings::aspectRatioOf(values.first().toInt()), 0.0);

    // Every other choice is labelled with the ratio it stretches the video to, as "16:9".
    for (qsizetype i = 1; i < labels.size(); ++i) {
        const QStringList terms = labels.at(i).split(QLatin1Char(':'));
        QCOMPARE(terms.size(), 2);
        QCOMPARE(VideoSettings::aspectRatioOf(values.at(i).toInt()), terms.at(0).toDouble() / terms.at(1).toDouble());
    }
}

void VideoSettingsTest::_videoSourcesFollowCameras()
{
    // The test's cameras stand in for this computer's. _updateVideoSources() is what a camera plugged in or unplugged
    // runs.
    QStringList cameras;
    VideoSettings videoSettings;
    videoSettings._cameraNames = [&cameras] { return cameras; };
    videoSettings._updateVideoSources();
    Fact* const videoSource = videoSettings.videoSource();
    const QVariantList fixedSources = videoSource->enumValues();
    QCOMPARE(fixedSources.first().toString(), QString::fromLatin1(VideoSettings::videoDisabled));
    QVERIFY(fixedSources.contains(QString::fromLatin1(VideoSettings::videoSourceRTSP)));

    TestFixtures::QmlFactory engine;
    const std::unique_ptr<QObject> comboBox = engine.create(kVideoSourceComboBoxQml, {{QStringLiteral("fact"), QVariant::fromValue(videoSource)}});
    QVERIFY2(comboBox, qPrintable(engine.lastError()));

    // Cameras plugged in are offered after the fixed sources, in the settings page's combo box too.
    cameras = {kTestCamera, kOtherTestCamera};
    videoSettings._updateVideoSources();
    QCOMPARE(videoSource->enumValues(), fixedSources + QVariantList({kTestCamera, kOtherTestCamera}));
    QCOMPARE(comboBox->property("count").toInt(), fixedSources.size() + 2);
    videoSource->setRawValue(kOtherTestCamera);
    QTRY_COMPARE_WITH_TIMEOUT(comboBox->property("currentText").toString(), kOtherTestCamera, TestTimeout::shortMs());

    // An unplugged camera that isn't selected is no longer offered, and the selected one still is.
    cameras = {kOtherTestCamera};
    videoSettings._updateVideoSources();
    QCOMPARE(videoSource->enumValues(), fixedSources + QVariantList({kOtherTestCamera}));
    QCOMPARE(comboBox->property("count").toInt(), fixedSources.size() + 1);
    QTRY_COMPARE_WITH_TIMEOUT(comboBox->property("currentText").toString(), kOtherTestCamera, TestTimeout::shortMs());

    // With the cameras as they were, the combo box is left alone.
    QSignalSpy enumsSpy(videoSource, &Fact::enumsChanged);
    videoSettings._updateVideoSources();
    QCOMPARE(enumsSpy.count(), 0);
}

void VideoSettingsTest::_absentStoredCameraStaysSelected_data()
{
    QTest::addColumn<QString>("setting");
    QTest::addColumn<QString>("noCamera");  ///< The setting's first choice, which selects no camera

    QTest::newRow("video source") << QString::fromLatin1(VideoSettings::videoSourceName) << QString::fromLatin1(VideoSettings::videoDisabled);
    QTest::newRow("tile camera") << QString::fromLatin1(VideoSettings::uvcTileCameraName) << QString();
}

void VideoSettingsTest::_absentStoredCameraStaysSelected()
{
    QFETCH(QString, setting);
    QFETCH(QString, noCamera);

    const QString notConnected = QStringLiteral("QGC Test Camera (not connected)");

    QStringList cameras;
    VideoSettings videoSettings;
    videoSettings._cameraNames = [&cameras] { return cameras; };
    // SettingsFacts ignore QSettings under unit tests, so the default stands in for the stored camera.
    videoSettings._nameToMetaDataMap[setting]->setRawDefaultValue(kTestCamera);
    Fact* const fact = videoSettings.property(setting.toLatin1().constData()).value<Fact*>();
    QVERIFY(fact);

    // A stored camera that isn't attached at startup stays selected, and listed as such.
    QCOMPARE(fact->rawValue().toString(), kTestCamera);
    QCOMPARE(fact->enumValues().first().toString(), noCamera);
    QCOMPARE(fact->enumValues().last().toString(), kTestCamera);
    QCOMPARE(fact->enumStringValue(), notConnected);

    // Plugged in, it is one of the cameras.
    cameras = {kOtherTestCamera, kTestCamera};
    videoSettings._updateVideoSources();
    QCOMPARE(fact->enumValues().mid(fact->enumValues().size() - 2), QVariantList({kOtherTestCamera, kTestCamera}));
    QCOMPARE(fact->enumStringValue(), kTestCamera);

    // Unplugged while selected, it stays selected.
    cameras.clear();
    videoSettings._updateVideoSources();
    QCOMPARE(fact->rawValue().toString(), kTestCamera);
    QCOMPARE(fact->enumStringValue(), notConnected);

    // Once no camera is selected, it is no longer offered.
    fact->setRawValue(noCamera);
    QTRY_VERIFY_WITH_TIMEOUT(!fact->enumValues().contains(kTestCamera), TestTimeout::shortMs());
    QCOMPARE(fact->rawValue().toString(), noCamera);
}

void VideoSettingsTest::_cameraFormatsFollowCamera()
{
    const QString mjpeg = QStringLiteral("1920x1080 30 fps MJPEG");
    const QString yuyv = QStringLiteral("640x480 30 fps YUYV");

    VideoSettings videoSettings;
    // SettingsFacts ignore QSettings under unit tests, so the default stands in for the stored format.
    videoSettings._nameToMetaDataMap[QString::fromLatin1(VideoSettings::uvcCameraFormatName)]->setRawDefaultValue(mjpeg);
    Fact* const format = videoSettings.uvcCameraFormat();

    // Without a camera Auto is offered, and the stored format, which stays selected.
    QCOMPARE(format->enumValues(), QVariantList({QString(), mjpeg}));
    QCOMPARE(format->enumStrings().first(), QStringLiteral("Auto"));
    QCOMPARE(format->enumStringValue(), QStringLiteral("1920x1080 30 fps MJPEG (not offered)"));

    // A camera's formats follow Auto.
    videoSettings.offerCameraFormats({mjpeg, yuyv});
    QCOMPARE(format->enumValues(), QVariantList({QString(), mjpeg, yuyv}));
    QCOMPARE(format->enumStringValue(), mjpeg);

    // A camera without the selected format leaves it selected, until another one is.
    videoSettings.offerCameraFormats({yuyv});
    QCOMPARE(format->enumValues(), QVariantList({QString(), yuyv, mjpeg}));
    format->setRawValue(QString());
    QTRY_COMPARE_WITH_TIMEOUT(format->enumValues(), QVariantList({QString(), yuyv}), TestTimeout::shortMs());
}

void VideoSettingsTest::_recordingCodecsAreThoseQtEncodes()
{
    VideoSettings videoSettings;
    const Fact* const codec = videoSettings.uvcRecordingCodec();

    QVariantList values{QString()};
    QStringList labels{QStringLiteral("Auto")};
    for (const QString& key : QtVideoRecorder::recordingCodecs()) {
        values.append(key);
        labels.append(QtVideoRecorder::recordingCodecName(key));
    }
    QCOMPARE(codec->enumValues(), values);
    QCOMPARE(codec->enumStrings(), labels);
}

void VideoSettingsTest::_overriddenVideoSourcesAreKept()
{
    const QVariantList sources({QString::fromLatin1(VideoSettings::videoSourceRTSP), QString::fromLatin1(VideoSettings::videoDisabled)});

    VideoSettings videoSettings;
    Fact* const videoSource = videoSettings.videoSource();
    // As a settings override file's enumValues leave the sources when the Fact is created.
    videoSource->setEnumInfo({QStringLiteral("RTSP"), QStringLiteral("Off")}, sources);

    videoSettings._updateVideoSources();
    QCOMPARE(videoSource->enumValues(), sources);
}

UT_REGISTER_TEST(VideoSettingsTest)
