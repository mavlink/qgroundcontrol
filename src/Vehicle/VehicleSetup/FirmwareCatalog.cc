#include "FirmwareCatalog.h"

#include <algorithm>

#include <QtCore/QCollator>
#include <QtCore/QFile>
#include <QtCore/QHash>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QMap>
#include <QtCore/QRegularExpression>
#include <QtCore/QStandardPaths>
#include <QtCore/QVersionNumber>
#include <QtGui/QTextBlock>
#include <QtGui/QTextCursor>
#include <QtGui/QTextDocument>

#include "Bootloader.h"
#include "JsonParsing.h"
#include "QGCFileDownload.h"
#include "QGCFileHelper.h"
#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(FirmwareCatalogLog, "Vehicle.VehicleSetup.FirmwareCatalog")

namespace {

// See PX4 Bootloader board_types.txt - https://raw.githubusercontent.com/PX4/PX4-Bootloader/master/board_types.txt
const QMap<uint32_t, QString> kPX4BoardNames{
    {9, "px4_fmu-v2_default"},
    {255, "px4_fmu-v3_default"},  // Simulated board id for V3 which is a V2 board which supports larger flash space
    {11, "px4_fmu-v4_default"},
    {13, "px4_fmu-v4pro_default"},
    {20, "uvify_core_default"},
    {50, "px4_fmu-v5_default"},
    {51, "px4_fmu-v5x_default"},
    {52, "px4_fmu-v6_default"},
    {53, "px4_fmu-v6x_default"},
    {54, "px4_fmu-v6u_default"},
    {56, "px4_fmu-v6c_default"},
    {57, "ark_fmu-v6x_default"},
    {59, "ark_fpv_default"},
    {35, "px4_fmu-v6xrt_default"},
    {63, "bearmetal_karu-vmu_default"},
    {55, "sky-drones_smartap-airlink_default"},
    {88, "airmind_mindpx-v2_default"},
    {12, "bitcraze_crazyflie_default"},
    {14, "bitcraze_crazyflie21_default"},
    {42, "omnibus_f4sd_default"},
    {33, "mro_x21_default"},
    {65, "intel_aerofc-v1_default"},
    {123, "holybro_kakutef7_default"},
    {41775, "modalai_fc-v1_default"},
    {41776, "modalai_fc-v2_default"},
    {78, "holybro_pix32v5_default"},
    {79, "holybro_can-gps-v1_default"},
    {28, "nxp_fmuk66-v3_default"},
    {30, "nxp_fmuk66-e_default"},
    {31, "nxp_fmurt1062-v1_default"},
    {37, "nxp_mr-tropic_default"},
    {85, "freefly_can-rtk-gps_default"},
    {120, "cubepilot_cubeyellow_default"},
    {136, "mro_x21-777_default"},
    {139, "holybro_durandal-v1_default"},
    {140, "cubepilot_cubeorange_default"},
    {1063, "cubepilot_cubeorangeplus_default"},
    {141, "mro_ctrl-zero-f7_default"},
    {142, "mro_ctrl-zero-f7-oem_default"},
    {212, "thepeach_k1_default"},
    {213, "thepeach_r1_default"},
    {1009, "cuav_nora_default"},
    {1010, "cuav_x7pro_default"},
    {1017, "mro_pixracerpro_default"},
    {1022, "mro_ctrl-zero-classic_default"},
    {1023, "mro_ctrl-zero-h7_default"},
    {1024, "mro_ctrl-zero-h7-oem_default"},
    {1048, "holybro_kakuteh7_default"},
    {1053, "holybro_kakuteh7v2_default"},
    {1054, "holybro_kakuteh7mini_default"},
    {1058, "holybro_kakuteh7mini_default"},
    {1105, "holybro_kakuteh7-wing_default"},
    {1110, "jfb_jfb110_default"},
    {1200, "jfb_jfb200_default"},
    {1209, "gearup_airbrainh743_default"},
    {1218, "amovlab_flycore_default"},
    {1198, "aedrox_aedroxh7_default"},
    {1123, "siyi_n7_default"},
    {1124, "3dr_ctrl-zero-h7-oem-revg_default"},
    {1940, "agam_megh7_default"},
    {1949, "agam_fmu-v6xrt_default"},
    {5600, "zeroone_x6_default"},
    {5900, "newbeedrone_pixnova_default"},
    {6110, "svehicle_e2_default"},
    {7000, "cuav_7-nano_default"},
    {7001, "cuav_fmu-v6x_default"},
    {7002, "cuav_x25-evo_default"},
    {7003, "cuav_x25-super_default"},
    {7004, "cuav_x25-mega_default"},
    {7120, "accton-godwit_ga1_default"},
    {7122, "accton-godwit_gfh7_default"},
    {1183, "narinfc_h7_default"},
};

const QMap<QString, FirmwareCatalog::BuildType> kManifestBuildTypes{
    {"OFFICIAL", FirmwareUpgradeController::StableFirmware},
    {"BETA", FirmwareUpgradeController::BetaFirmware},
    {"DEV", FirmwareUpgradeController::DeveloperFirmware},
};

const QMap<QString, FirmwareCatalog::VehicleType> kManifestVehicleTypes{
    {"Copter", FirmwareUpgradeController::CopterFirmware},      {"HELICOPTER", FirmwareUpgradeController::HeliFirmware}, {"FIXED_WING", FirmwareUpgradeController::PlaneFirmware},
    {"GROUND_ROVER", FirmwareUpgradeController::RoverFirmware}, {"SUBMARINE", FirmwareUpgradeController::SubFirmware},
};

/// Where the ArduPilot sources keep the release notes of a vehicle
QString arduPilotNotesFolder(FirmwareCatalog::VehicleType vehicleType)
{
    switch (vehicleType) {
    case FirmwareUpgradeController::CopterFirmware:
    case FirmwareUpgradeController::HeliFirmware:
        return QStringLiteral("ArduCopter");
    case FirmwareUpgradeController::PlaneFirmware:
        return QStringLiteral("ArduPlane");
    case FirmwareUpgradeController::RoverFirmware:
        return QStringLiteral("Rover");
    case FirmwareUpgradeController::SubFirmware:
        return QStringLiteral("ArduSub");
    default:
        return QString();
    }
}

/// A QML Text can show Markdown itself, but not with links in a color which can be read on a dark background
QString richTextFromMarkdown(QString markdown)
{
    if (markdown.isEmpty()) {
        return QString();
    }

    // Images become links and HTML is shown as text, so that notes can't make the page load anything
    static const QRegularExpression imageStart(QStringLiteral("!+\\["));
    markdown.replace(imageStart, QStringLiteral("["));
    QTextDocument document;
    document.setMarkdown(markdown, QTextDocument::MarkdownFeatures(QTextDocument::MarkdownDialectGitHub) | QTextDocument::MarkdownNoHTML);

    QList<QTextCursor> links;
    for (QTextBlock block = document.begin(); block.isValid(); block = block.next()) {
        for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (fragment.charFormat().isAnchor()) {
                QTextCursor cursor(&document);
                cursor.setPosition(fragment.position());
                cursor.setPosition(fragment.position() + fragment.length(), QTextCursor::KeepAnchor);
                links.append(cursor);
            }
        }
    }
    for (QTextCursor& link : links) {
        QTextCharFormat format = link.charFormat();
        format.clearForeground();
        link.setCharFormat(format);
    }

    // The font is up to the page
    static const QRegularExpression bodyStyle(QStringLiteral("<body style=\"[^\"]*\">"));
    return document.toHtml().replace(bodyStyle, QStringLiteral("<body>"));
}

/// FMUv3 boards report the board id of FMUv2, which is what the manifest lists them under
uint32_t manifestBoardId(uint32_t boardId)
{
    return boardId == Bootloader::boardIDPX4FMUV3 ? Bootloader::boardIDPX4FMUV2 : boardId;
}

QString withoutVersionPrefix(const QString& version)
{
    return version.startsWith(QLatin1Char('v'), Qt::CaseInsensitive) ? version.mid(1) : version;
}

}  // namespace

FirmwareCatalog::FirmwareCatalog(QObject* parent)
    : QObject(parent)
{}

int FirmwareCatalog::compareVersions(const QString& left, const QString& right)
{
    const QString leftVersion = withoutVersionPrefix(left);
    const QString rightVersion = withoutVersionPrefix(right);
    qsizetype leftSuffixIndex = 0;
    qsizetype rightSuffixIndex = 0;
    const int numberOrder = QVersionNumber::compare(QVersionNumber::fromString(leftVersion, &leftSuffixIndex), QVersionNumber::fromString(rightVersion, &rightSuffixIndex));
    if (numberOrder != 0) {
        return numberOrder;
    }

    const QString leftSuffix = leftVersion.mid(leftSuffixIndex);
    const QString rightSuffix = rightVersion.mid(rightSuffixIndex);
    if (leftSuffix.isEmpty() || rightSuffix.isEmpty()) {
        return static_cast<int>(leftSuffix.isEmpty()) - static_cast<int>(rightSuffix.isEmpty());
    }
    // alpha, beta and rc are in alphabetical order, the number after them is not
    QCollator collator(QLocale::English);
    collator.setNumericMode(true);
    return collator.compare(leftSuffix, rightSuffix);
}

QList<FirmwareCatalog::Entry> FirmwareCatalog::entries(Stack stack, BuildType buildType, VehicleType vehicleType, uint32_t boardId) const
{
    QList<Entry> found;

    switch (stack) {
    case FirmwareUpgradeController::AutoPilotStackPX4: {
        static const QMap<BuildType, QString> folders{
            {FirmwareUpgradeController::StableFirmware, "stable"},
            {FirmwareUpgradeController::BetaFirmware, "beta"},
            {FirmwareUpgradeController::DeveloperFirmware, "master"},
        };
        if (kPX4BoardNames.contains(boardId) && folders.contains(buildType)) {
            found.append({
                .stack = stack,
                .buildType = buildType,
                .boardId = boardId,
                .version = px4Version(buildType),
                .url = QStringLiteral("https://px4-travis.s3.amazonaws.com/Firmware/%1/%2.px4").arg(folders.value(buildType), kPX4BoardNames.value(boardId)),
                .olderThanStable = (buildType == FirmwareUpgradeController::BetaFirmware) && px4BetaOlderThanStable(),
            });
        }
        break;
    }
    case FirmwareUpgradeController::AutoPilotStackAPM:
        std::ranges::copy_if(_arduPilotEntries, std::back_inserter(found), [&](const Entry& entry) {
            return entry.buildType == buildType && entry.vehicleType == vehicleType && entry.boardId == manifestBoardId(boardId) &&
                !(entry.fmuv2 && boardId == Bootloader::boardIDPX4FMUV3);
        });
        break;
    case FirmwareUpgradeController::SiKRadio: {
        static const QMap<uint32_t, QString> radioNames{
            {Bootloader::boardIDSiKRadio1000, "hm_trp"},
            {Bootloader::boardIDSiKRadio1060, "hb1060"},
        };
        if (buildType == FirmwareUpgradeController::StableFirmware && radioNames.contains(boardId)) {
            found.append({
                .stack = stack,
                .boardId = boardId,
                .url = QStringLiteral("https://firmware.ardupilot.org/SiK/stable/radio~%1.ihx").arg(radioNames.value(boardId)),
            });
        }
        break;
    }
    default:
        break;
    }

    return found;
}

QString FirmwareCatalog::px4Version(BuildType buildType) const
{
    switch (buildType) {
    case FirmwareUpgradeController::StableFirmware:
        return _px4StableVersion;
    case FirmwareUpgradeController::BetaFirmware:
        return _px4BetaVersion;
    default:
        return QString();
    }
}

bool FirmwareCatalog::px4BetaOlderThanStable() const
{
    return !_px4StableVersion.isEmpty() && !_px4BetaVersion.isEmpty() && compareVersions(_px4BetaVersion, _px4StableVersion) < 0;
}

QString FirmwareCatalog::arduPilotVersionForCommit(const QString& commit, uint32_t boardId) const
{
    constexpr qsizetype shortestHash = 7;
    if (commit.length() < shortestHash) {
        return QString();
    }

    QString version;
    for (const Entry& entry : _arduPilotEntries) {
        if (entry.boardId == manifestBoardId(boardId) && entry.commit.startsWith(commit, Qt::CaseInsensitive)) {
            if (!version.isEmpty() && version != entry.version) {
                return QString();
            }
            version = entry.version;
        }
    }
    return version;
}

void FirmwareCatalog::downloadPX4Versions()
{
    QGCFileDownload* const downloader = new QGCFileDownload(this);
    connect(downloader, &QGCFileDownload::finished, downloader, &QObject::deleteLater);
    connect(downloader, &QGCFileDownload::finished, this, &FirmwareCatalog::_px4ReleasesDownloadComplete);
    if (!downloader->start(QStringLiteral("https://api.github.com/repos/PX4/Firmware/releases"))) {
        qCWarning(FirmwareCatalogLog) << "PX4 releases github download did not start:" << downloader->errorString();
        downloader->deleteLater();
    }
}

void FirmwareCatalog::_px4ReleasesDownloadComplete(bool success, const QString& localFile, const QString& errorMsg)
{
    if (!success) {
        qCWarning(FirmwareCatalogLog) << "PX4 releases github download failed" << errorMsg;
        return;
    }

    QString errorString;
    QJsonDocument doc;
    if (!JsonParsing::isJsonFile(localFile, doc, errorString)) {
        qCWarning(FirmwareCatalogLog) << "Unable to open px4 releases json document" << localFile << errorString;
        return;
    }
    if (!doc.isArray()) {
        qCWarning(FirmwareCatalogLog) << "px4 releases json document is not an array" << localFile;
        return;
    }

    // Releases are listed by date, so a late fix for an older version can come before the latest version
    QString stableVersion;
    QString betaVersion;
    QHash<QString, QString> notes;
    const QJsonArray releases = doc.array();
    for (const QJsonValue& value : releases) {
        const QJsonObject release = value.toObject();
        const QString version = release["tag_name"].toString();
        QString& latest = release["prerelease"].toBool() ? betaVersion : stableVersion;
        if (!version.isEmpty() && (latest.isEmpty() || compareVersions(version, latest) > 0)) {
            latest = version;
        }
        notes.insert(version, release["body"].toString());
    }
    qCDebug(FirmwareCatalogLog) << "PX4 stable:" << stableVersion << "beta:" << betaVersion;

    _px4StableVersion = stableVersion;
    _px4BetaVersion = betaVersion;
    _px4Notes = notes;
    emit px4VersionsChanged();
}

void FirmwareCatalog::downloadArduPilotManifest()
{
    _setDownloadingArduPilotManifest(true);

    QGCFileDownload* const downloader = new QGCFileDownload(this);
    connect(downloader, &QGCFileDownload::finished, downloader, &QObject::deleteLater);
    connect(downloader, &QGCFileDownload::finished, this, &FirmwareCatalog::_arduPilotManifestDownloadComplete);
    downloader->setAutoDecompress(true);
    if (!downloader->start(QStringLiteral("https://firmware.ardupilot.org/manifest.json.gz"))) {
        qCWarning(FirmwareCatalogLog) << "ArduPilot Manifest download did not start:" << downloader->errorString();
        downloader->deleteLater();
        _setDownloadingArduPilotManifest(false);
    }
}

void FirmwareCatalog::_arduPilotManifestDownloadComplete(bool success, const QString& localFile, const QString& errorMsg)
{
    if (!success) {
        qCWarning(FirmwareCatalogLog) << "ArduPilot Manifest download failed" << errorMsg;
        _setDownloadingArduPilotManifest(false);
        return;
    }

    QString errorString;
    QJsonDocument doc;
    if (!JsonParsing::isJsonFile(localFile, doc, errorString)) {
        qCWarning(FirmwareCatalogLog) << "Json file read failed" << errorString;
        _setDownloadingArduPilotManifest(false);
        return;
    }

    _arduPilotEntries.clear();
    const auto buildKey = [](const Entry& entry) { return QStringLiteral("%1/%2/%3").arg(entry.boardId).arg(entry.vehicleType).arg(entry.platform); };
    QHash<QString, QString> stableVersions;

    const QJsonArray firmwareArray = doc.object()["firmware"].toArray();
    for (const QJsonValue& value : firmwareArray) {
        const QJsonObject firmware = value.toObject();
        const QString buildType = firmware["mav-firmware-version-type"].toString();
        const QString vehicleType = firmware["mav-type"].toString();
        const QString platform = firmware["platform"].toString();

        if (firmware["format"].toString() != QStringLiteral("apj") || !kManifestBuildTypes.contains(buildType) || !kManifestVehicleTypes.contains(vehicleType)) {
            continue;
        }
        if (platform.contains(QStringLiteral("-heli")) && kManifestVehicleTypes.value(vehicleType) != FirmwareUpgradeController::HeliFirmware) {
            continue;
        }

        const QString brandName = firmware["brand_name"].toString();
        Entry entry{
            .stack = FirmwareUpgradeController::AutoPilotStackAPM,
            .buildType = kManifestBuildTypes.value(buildType),
            .vehicleType = kManifestVehicleTypes.value(vehicleType),
            .boardId = static_cast<uint32_t>(firmware["board_id"].toInt()),
            .boardName = brandName.isEmpty() ? platform : brandName,
            .platform = platform,
            // mav-firmware-version leaves out suffixes such as -beta1
            .version = withoutVersionPrefix(firmware["mav-firmware-version-str"].toString()),
            .commit = firmware["git-sha"].toString(),
            .url = firmware["url"].toString(),
            .size = static_cast<quint32>(firmware["image_size"].toInt()),
            .fmuv2 = platform.contains(QStringLiteral("fmuv2")),
        };
        const QJsonArray bootloaderNames = firmware["bootloader_str"].toArray();
        for (const QJsonValue& name : bootloaderNames) {
            entry.bootloaderNames.append(name.toString());
        }
        if (entry.buildType == FirmwareUpgradeController::StableFirmware) {
            stableVersions.insert(buildKey(entry), entry.version);
        }
        _arduPilotEntries.append(entry);
    }

    for (Entry& entry : _arduPilotEntries) {
        const QString stableVersion = stableVersions.value(buildKey(entry));
        entry.olderThanStable = (entry.buildType == FirmwareUpgradeController::BetaFirmware) && !stableVersion.isEmpty() && compareVersions(entry.version, stableVersion) < 0;
    }

    emit arduPilotManifestChanged();
    _setDownloadingArduPilotManifest(false);
}

void FirmwareCatalog::_setDownloadingArduPilotManifest(bool downloading)
{
    if (_downloadingArduPilotManifest != downloading) {
        _downloadingArduPilotManifest = downloading;
        emit downloadingArduPilotManifestChanged();
    }
}

void FirmwareCatalog::downloadArduPilotNotes(VehicleType vehicleType)
{
    const QString folder = arduPilotNotesFolder(vehicleType);
    if (folder.isEmpty() || _arduPilotNotes.contains(folder) || _downloadingArduPilotNotes.contains(folder)) {
        return;
    }

    QGCFileDownload* const downloader = new QGCFileDownload(this);
    connect(downloader, &QGCFileDownload::finished, downloader, &QObject::deleteLater);
    connect(downloader, &QGCFileDownload::finished, this,
            [this, folder](bool success, const QString& localFile, const QString& errorMsg) { _arduPilotNotesDownloadComplete(folder, success, localFile, errorMsg); });
    // The file has the same name for every vehicle
    downloader->setOutputPath(QGCFileHelper::joinPath(QStandardPaths::writableLocation(QStandardPaths::TempLocation), folder + QStringLiteral("-ReleaseNotes.txt")));
    if (!downloader->start(QStringLiteral("https://raw.githubusercontent.com/ArduPilot/ardupilot/master/%1/ReleaseNotes.txt").arg(folder))) {
        qCWarning(FirmwareCatalogLog) << "ArduPilot release notes download did not start:" << downloader->errorString();
        downloader->deleteLater();
        return;
    }
    _downloadingArduPilotNotes.insert(folder);
    emit arduPilotNotesChanged();
}

void FirmwareCatalog::_arduPilotNotesDownloadComplete(const QString& folder, bool success, const QString& localFile, const QString& errorMsg)
{
    _downloadingArduPilotNotes.remove(folder);

    QFile file(localFile);
    if (!success) {
        qCWarning(FirmwareCatalogLog) << "ArduPilot release notes download failed" << folder << errorMsg;
    } else if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        qCWarning(FirmwareCatalogLog) << "Unable to open ArduPilot release notes" << localFile << file.errorString();
    } else {
        _arduPilotNotes.insert(folder, QString::fromUtf8(file.readAll()));
    }
    emit arduPilotNotesChanged();
}

bool FirmwareCatalog::downloadingArduPilotNotes(VehicleType vehicleType) const
{
    return _downloadingArduPilotNotes.contains(arduPilotNotesFolder(vehicleType));
}

FirmwareCatalog::ReleaseNotes FirmwareCatalog::releaseNotes(Stack stack, VehicleType vehicleType, const QString& version) const
{
    if (version.isEmpty()) {
        return {};
    }

    switch (stack) {
    case FirmwareUpgradeController::AutoPilotStackPX4: {
        return {
            .text = richTextFromMarkdown(_px4Notes.value(version).trimmed()),
            .richText = true,
            .url = QStringLiteral("https://github.com/PX4/PX4-Autopilot/releases/tag/") + version,
        };
    }
    case FirmwareUpgradeController::AutoPilotStackAPM: {
        const QString folder = arduPilotNotesFolder(vehicleType);
        if (folder.isEmpty()) {
            return {};
        }
        return {
            .text = _arduPilotNotesForVersion(_arduPilotNotes.value(folder), version),
            .url = QStringLiteral("https://github.com/ArduPilot/ardupilot/blob/master/%1/ReleaseNotes.txt").arg(folder),
        };
    }
    default:
        return {};
    }
}

QString FirmwareCatalog::_arduPilotNotesForVersion(const QString& allNotes, const QString& version)
{
    // "Release 4.7.3 14-November-2026 / 4.7.3-beta1 13-Oct-2026", in older notes also "Sub-4.5.0 beta1 22-February-2024"
    static const QRegularExpression heading(QStringLiteral(R"(^(?:Release|Copter|Plane|Rover|Sub)[- ]v?\d+\.\d+.*$)"), QRegularExpression::MultilineOption);
    static const QRegularExpression headingVersion(QStringLiteral(R"((\d+(?:\.\d+)+)(?:[- ]?((?:beta|rc)-?\d*))?)"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression separators(QStringLiteral(R"(\A[\s=-]+(?=\n)|\n[\s=-]+\z)"));

    qsizetype start = -1;
    QRegularExpressionMatchIterator headings = heading.globalMatch(allNotes);
    while (headings.hasNext()) {
        const QRegularExpressionMatch match = headings.next();
        if (start >= 0) {
            return allNotes.sliced(start, match.capturedStart() - start).remove(separators).trimmed();
        }
        QRegularExpressionMatchIterator versions = headingVersion.globalMatch(match.captured());
        while (versions.hasNext()) {
            const QRegularExpressionMatch named = versions.next();
            const QString name = named.captured(2).isEmpty() ? named.captured(1) : named.captured(1) + QLatin1Char('-') + named.captured(2);
            if (name.compare(version, Qt::CaseInsensitive) == 0) {
                start = match.capturedEnd();
                break;
            }
        }
    }
    return start >= 0 ? allNotes.sliced(start).remove(separators).trimmed() : QString();
}
