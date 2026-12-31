#include "VideoBackend.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QSettings>

#include "AppSettings.h"
#include "QtMultimedia/QtMultimediaVideoReceiver.h"
#include "SettingsManager.h"
#include "VideoSettings.h"

#ifdef QGC_GST_STREAMING
#include "GStreamer/GStreamerVideoBackend.h"
#endif

#ifdef QGC_FFMPEG_VIDEO
#include "FFmpeg/FFmpegVideoReceiver.h"
#endif

namespace {

/// Without GStreamer: streams play in Qt Multimedia's player, which needs no setup.
class QtMultimediaVideoBackend final : public VideoBackend
{
public:
    Capabilities capabilities() const override
    {
        // The optional FFmpeg receiver decodes in hardware unless the CPU video path is forced.
        return {.gpuVideoPath = hasFFmpeg()};
    }
};

}  // namespace

bool VideoBackend::hasFFmpeg()
{
#ifdef QGC_FFMPEG_VIDEO
    return true;
#else
    return false;
#endif
}

VideoBackend& VideoBackend::instance()
{
#ifdef QGC_GST_STREAMING
    static GStreamerVideoBackend backend;
#else
    static QtMultimediaVideoBackend backend;
#endif
    return backend;
}

void VideoBackend::pruneUnavailableDecoders(VideoSettings& settings)
{
    if (!capabilities().pipelineSettings) {
        return;
    }
    static const QList<VideoDecoderOption> hardwareFamilies{
        VideoDecoderOption::NVIDIA, VideoDecoderOption::VAAPI, VideoDecoderOption::DirectX3D, VideoDecoderOption::VideoToolbox, VideoDecoderOption::Intel,
    };

    const QList<VideoDecoderOption> available = availableDecoderFamilies();
    Fact* const fact = settings.forceVideoDecoder();
    FactMetaData* const metaData = fact->metaData();
    bool pruned = false;
    for (const auto family : hardwareFamilies) {
        // removeEnumInfo() qWarns on an absent value, so skip families not in the enum; values are
        // stored as QVariant(int), so match that representation.
        const QVariant familyValue = static_cast<int>(family);
        if (!available.contains(family) && metaData->enumValues().contains(familyValue)) {
            metaData->removeEnumInfo(familyValue);
            pruned = true;
        }
    }

    if (pruned) {
        // Backend init is async — refresh any live FactComboBox bound to this fact.
        emit fact->enumsChanged();
    }
    if (!metaData->enumValues().contains(fact->rawValue())) {
        fact->setRawValue(static_cast<int>(VideoDecoderOption::Default));
    }
}

VideoReceiver* VideoBackend::createReceiver(QObject* parent)
{
    const Fact* const chosen = SettingsManager::instance()->videoSettings()->videoBackend();
#ifdef QGC_FFMPEG_VIDEO
    if (chosen->rawValue().toInt() == VideoSettings::VideoBackendFFmpeg) {
        return new FFmpegVideoReceiver(parent);
    }
#endif
    if (chosen->rawValue().toInt() != VideoSettings::VideoBackendQtMultimedia) {
        if (VideoReceiver* const receiver = createOwnReceiver(parent)) {
            return receiver;
        }
    }
    return new QtMultimediaVideoReceiver(parent);
}

void VideoBackend::configureQtMultimedia()
{
#ifdef Q_OS_ANDROID
    // Qt defect, seen in Qt 6.12.1 on Android: the recorder can't encode the frames of a MediaCodec decoder, which
    // exist only on the decoder's surface, so a stream QtMultimediaVideoReceiver plays couldn't be recorded. Its player
    // decodes in software where no device type is named; it has no setting of its own for that. The user's value wins.
    constexpr const char* kDecodingDevicesEnv = "QT_FFMPEG_DECODING_HW_DEVICE_TYPES";
    if (!qEnvironmentVariableIsSet(kDecodingDevicesEnv)) {
        (void) qputenv(kDecodingDevicesEnv, ",");
    }
#endif
}

QString VideoBackend::initFailureMessage() const
{
    return QCoreApplication::translate("VideoBackend", "Video streaming failed to initialize.");
}

std::optional<int> VideoBackend::persistedDebugLevel()
{
    QSettings settings;
    settings.beginGroup(QString::fromLatin1(AppSettings::settingsGroup));
    if (settings.contains(AppSettings::gstDebugLevelName)) {
        return settings.value(AppSettings::gstDebugLevelName).toInt();
    }
    return std::nullopt;
}
