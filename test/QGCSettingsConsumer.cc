#include <utility>

#include <QtCore/QCoreApplication>
#include <QtCore/QList>
#include <QtCore/QSettings>
#include <QtCore/QTemporaryDir>

#include "APMMavlinkStreamRateSettings.h"
#include "AppSettings.h"
#include "SettingsManager.h"
#include "VideoSettings.h"

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir directory;
    if (!directory.isValid()) {
        return 1;
    }
    QCoreApplication::setOrganizationName(QStringLiteral("QGCSettingsConsumer"));
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.path());
    QSettings().setValue(QStringLiteral("savePath"), directory.path());

    SettingsGroup::setVisibilityProvider([](const QString& group) { return group != QStringLiteral("Video"); });
    SettingsManager settings;
    settings.init({MAV_AUTOPILOT_PX4}, {.ffmpeg = true});
    SettingsGroup::setVisibilityProvider(nullptr);
    if (settings.appSettings()->preferredFirmwareClass()->rawValue().toInt() != MAV_AUTOPILOT_PX4) {
        return 2;
    }
    VideoSettings* const video = settings.videoSettings();
    if (video->userVisible() || !video->backendTakesDecoderSettings(VideoSettings::VideoBackendFFmpeg)) {
        return 3;
    }

    APMMavlinkStreamRateSettings* const rates = settings.apmMavlinkStreamRateSettings();
    using Request = std::pair<MAV_DATA_STREAM, uint16_t>;
    QList<Request> requests;
    (void) QObject::connect(
        rates, &APMMavlinkStreamRateSettings::streamRateChanged, &settings, [&requests](MAV_DATA_STREAM stream, uint16_t rate) { requests.emplaceBack(stream, rate); });
    rates->streamRatePosition()->setRawValue(-1);
    rates->streamRatePosition()->setRawValue(0);
    rates->streamRateExtra1()->setRawValue(5);
    const QList<Request> expected{{MAV_DATA_STREAM_POSITION, 0}, {MAV_DATA_STREAM_EXTRA1, 5}};
    return requests == expected ? 0 : 4;
}
