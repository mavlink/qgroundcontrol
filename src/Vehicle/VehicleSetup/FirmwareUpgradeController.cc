#include "FirmwareUpgradeController.h"

#include <algorithm>

#include <QtCore/QVersionNumber>

#include "AppMessages.h"
#include "Fact.h"
#include "FirmwareCatalog.h"
#include "FirmwareImage.h"
#include "FirmwarePluginManager.h"
#include "FirmwareUpgradeSettings.h"
#include "LinkManager.h"
#include "MultiVehicleManager.h"
#include "PX4FirmwareUpgradeThread.h"
#include "QGCCorePlugin.h"
#include "QGCFileDownload.h"
#include "QGCLoggingCategory.h"
#include "QGCOptions.h"
#include "SettingsManager.h"

QGC_LOGGING_CATEGORY(FirmwareUpgradeControllerLog, "Vehicle.VehicleSetup.FirmwareUpgradeController")

namespace {

constexpr FirmwareUpgradeController::FirmwareBuildType_t kDownloadedBuildTypes[] = {
    FirmwareUpgradeController::StableFirmware,
    FirmwareUpgradeController::BetaFirmware,
    FirmwareUpgradeController::DeveloperFirmware,
};

/// @return true: this build of the application supports vehicles which run the flight stack
bool stackSupported(FirmwareUpgradeController::AutoPilotStackType_t stack)
{
    return FirmwarePluginManager::instance()->firmwareClassSupported(
        stack == FirmwareUpgradeController::AutoPilotStackAPM ? QGCMAVLink::FirmwareClassArduPilot : QGCMAVLink::FirmwareClassPX4);
}

}  // namespace

/// @Brief Constructs a new FirmwareUpgradeController Widget. This widget is used within the PX4VehicleConfig set of screens.
FirmwareUpgradeController::FirmwareUpgradeController(void)
    : _singleFirmwareURL(QGCCorePlugin::instance()->options()->firmwareUpgradeSingleURL())
    , _singleFirmwareMode(!_singleFirmwareURL.isEmpty())
    , _catalog(new FirmwareCatalog(this))
    , _image(nullptr)
    , _apmVehicleTypeSetting(SettingsManager::instance()->firmwareUpgradeSettings()->apmVehicleType())
{
    _threadController = new PX4FirmwareUpgradeThreadController(this);
    Q_CHECK_PTR(_threadController);

    connect(_threadController, &PX4FirmwareUpgradeThreadController::foundBoard, this, &FirmwareUpgradeController::_foundBoard);
    connect(_threadController, &PX4FirmwareUpgradeThreadController::boardGone, this, &FirmwareUpgradeController::_boardGone);
    connect(_threadController, &PX4FirmwareUpgradeThreadController::foundBoardInfo, this, &FirmwareUpgradeController::_foundBoardInfo);
    connect(_threadController, &PX4FirmwareUpgradeThreadController::error, this, &FirmwareUpgradeController::_error);
    connect(_threadController, &PX4FirmwareUpgradeThreadController::updateProgress, this, &FirmwareUpgradeController::_updateProgress);
    connect(_threadController, &PX4FirmwareUpgradeThreadController::status, this, &FirmwareUpgradeController::_status);
    connect(_threadController, &PX4FirmwareUpgradeThreadController::eraseStarted, this, &FirmwareUpgradeController::_eraseStarted);
    connect(_threadController, &PX4FirmwareUpgradeThreadController::eraseComplete, this, &FirmwareUpgradeController::_eraseComplete);
    connect(_threadController, &PX4FirmwareUpgradeThreadController::programStarted, this, [this] { _enterFlashState(FlashState::Programming); });
    connect(_threadController, &PX4FirmwareUpgradeThreadController::verifyStarted, this, [this] { _enterFlashState(FlashState::Verifying); });
    connect(_threadController, &PX4FirmwareUpgradeThreadController::rebootStarted, this, [this] { _enterFlashState(FlashState::Rebooting); });
    connect(_threadController, &PX4FirmwareUpgradeThreadController::flashComplete, this, &FirmwareUpgradeController::_flashComplete);
    connect(_threadController, &PX4FirmwareUpgradeThreadController::portsAvailable, this, &FirmwareUpgradeController::_portsAvailable);

    connect(&_eraseTimer, &QTimer::timeout, this, &FirmwareUpgradeController::_eraseProgressTick);

    connect(_apmVehicleTypeSetting, &Fact::rawValueChanged, this, &FirmwareUpgradeController::_updateReleases);
    connect(_catalog, &FirmwareCatalog::px4VersionsChanged, this, &FirmwareUpgradeController::_updateReleases);
    connect(_catalog, &FirmwareCatalog::arduPilotManifestChanged, this, &FirmwareUpgradeController::_updateReleases);
    connect(_catalog, &FirmwareCatalog::arduPilotNotesChanged, this, &FirmwareUpgradeController::_updateReleaseNotes);
    connect(_catalog, &FirmwareCatalog::arduPilotManifestChanged, this, &FirmwareUpgradeController::preparedFirmwareChanged);
    connect(_catalog, &FirmwareCatalog::downloadingArduPilotManifestChanged, this, &FirmwareUpgradeController::_updateReleases);
    connect(_catalog, &FirmwareCatalog::downloadingArduPilotManifestChanged, this, &FirmwareUpgradeController::downloadingFirmwareListChanged);

    // Tests must not depend on the firmware servers
    if (!QGC::runningUnitTests()) {
        if (stackSupported(AutoPilotStackAPM)) {
            _catalog->downloadArduPilotManifest();
        }
        if (stackSupported(AutoPilotStackPX4)) {
            _catalog->downloadPX4Versions();
        }
    }
}

FirmwareUpgradeController::~FirmwareUpgradeController()
{
    LinkManager::instance()->setConnectionsAllowed();
}

void FirmwareUpgradeController::_suspendConnections()
{
    LinkManager::instance()->setConnectionsSuspended(tr("Connect not allowed during Firmware Upgrade."));

    // FIXME: Why did we get here with active vehicle?
    if (!MultiVehicleManager::instance()->activeVehicle()) {
        // We have to disconnect any inactive links
        LinkManager::instance()->disconnectAll();
    }
}

void FirmwareUpgradeController::startBoardSearch(void)
{
    _suspendConnections();

    _setFlashState(FlashState::Idle);
    _bootloaderFound = false;
    _threadController->startFindBoardLoop();
}

void FirmwareUpgradeController::prepareFirmware(const QString& source)
{
    if (!_bootloaderFound || _flashing()) {
        return;
    }
    _firmwareFilename = source;
    _downloadFirmware();
}

void FirmwareUpgradeController::chooseFirmware()
{
    if (!_bootloaderFound || _flashing()) {
        return;
    }
    _abandonDownload();
    _discardPreparedFirmware();
    _setFlashState(FlashState::SelectingFirmware);
}

void FirmwareUpgradeController::cancel(void)
{
    if (_flashState == FlashState::Idle || _flashing()) {
        return;
    }
    _stopUpgrade();
    _setFlashState(FlashState::Idle);
}

void FirmwareUpgradeController::_stopUpgrade()
{
    _eraseTimer.stop();
    _abandonDownload();
    _discardPreparedFirmware();
    _bootloaderFound = false;
    _threadController->cancel();
}

void FirmwareUpgradeController::_abandonDownload()
{
    // Cancelling reports the download as finished, which must not count as a failure
    QGCFileDownload* const downloader = _activeDownloader;
    _activeDownloader = nullptr;
    if (downloader) {
        downloader->cancel();
    }
}

void FirmwareUpgradeController::_discardPreparedFirmware()
{
    if (_image) {
        delete _image;
        _image = nullptr;
        emit preparedFirmwareChanged();
    }
}

void FirmwareUpgradeController::_setFlashState(FlashState state)
{
    if (_flashState == state) {
        return;
    }
    qCDebug(FirmwareUpgradeControllerLog) << _flashState << "->" << state;

    if (state == FlashState::Failed) {
        _failedState = _flashState;
    } else {
        _failedState = FlashState::Idle;
        _errorString.clear();
    }
    _flashState = state;
    emit flashStateChanged();

    switch (state) {
    case FlashState::WaitingForBootloader:
    case FlashState::Downloading:
    case FlashState::Erasing:
    case FlashState::Programming:
    case FlashState::Verifying:
        _setProgress(0);
        break;
    case FlashState::Complete:
        _setProgress(1);
        break;
    default:
        break;
    }
}

/// Follows the worker thread through the flash. What it reports is queued, so it can arrive after the flash has ended.
void FirmwareUpgradeController::_enterFlashState(FlashState state)
{
    if (_flashing()) {
        _setFlashState(state);
    }
}

void FirmwareUpgradeController::_setProgress(double progress)
{
    if (_progress != progress) {
        _progress = progress;
        emit progressChanged();
    }
}

QString FirmwareUpgradeController::preparedFirmwareIdentity() const
{
    return _image ? _image->identity() : QString();
}

QString FirmwareUpgradeController::preparedFirmwareVersion() const
{
    const QString identity = preparedFirmwareIdentity();
    const QString number = identity.startsWith(QLatin1Char('v')) ? identity.mid(1) : identity;
    // A commit hash can start with digits, but has no dots
    if (QVersionNumber::fromString(number).segmentCount() > 1) {
        return identity;
    }
    return _catalog->arduPilotVersionForCommit(identity, _bootloaderBoardID);
}

quint32 FirmwareUpgradeController::preparedFirmwareSize() const
{
    return _image ? _image->imageSize() : 0;
}

void FirmwareUpgradeController::flashPort(const QString& systemLocation)
{
    qCDebug(FirmwareUpgradeControllerLog) << "flashPort" << systemLocation;
    if (flashActive()) {
        return;
    }
    // The end of a previous flash allowed connections again
    _suspendConnections();
    _bootloaderFound = false;
    _setFlashState(FlashState::WaitingForBootloader);
    _threadController->setTargetPort(systemLocation);
}

void FirmwareUpgradeController::_portsAvailable(const QVariantList& ports)
{
    if (_availablePorts != ports) {
        _availablePorts = ports;
        emit availablePortsChanged();
    }
}

void FirmwareUpgradeController::_foundBoard(bool firstAttempt, const QSerialPortInfo& info, int boardType, QString boardName)
{
    _boardInfo = info;
    _boardType = static_cast<QGCSerialPortInfo::BoardType_t>(boardType);
    if (!boardName.isEmpty()) {
        _boardTypeName = boardName;
    } else if (!info.description().isEmpty()) {
        _boardTypeName = info.description();
    } else {
        _boardTypeName = info.portName();
    }

    _replugRequired = firstAttempt;

    qCDebug(FirmwareUpgradeControllerLog) << _boardType << _boardTypeName;
    emit boardFound();
}

void FirmwareUpgradeController::_boardGone(void)
{
    emit boardGone();
}

/// @brief Called when the bootloader is connected to by the findBootloader process. Moves the state machine
///         to the next step.
void FirmwareUpgradeController::_foundBoardInfo(int bootloaderVersion, int boardID, int flashSize)
{
    if (_flashState != FlashState::WaitingForBootloader) {
        // Crossed with a cancel
        return;
    }

    _bootloaderFound = true;
    _bootloaderVersion = static_cast<uint32_t>(bootloaderVersion);
    _bootloaderBoardID = static_cast<uint32_t>(boardID);
    _bootloaderBoardFlashSize = static_cast<uint32_t>(flashSize);

    _appendStatusLog(tr("Connected to bootloader:"));
    _appendStatusLog(tr("  Version: %1").arg(_bootloaderVersion));
    _appendStatusLog(tr("  Board ID: %1").arg(_bootloaderBoardID));
    _appendStatusLog(tr("  Flash size: %1").arg(_bootloaderBoardFlashSize));

    // Known before the choice starts, or it would begin with what another board had
    _updateReleases();
    _setFlashState(FlashState::SelectingFirmware);
    if (sikRadio()) {
        // There is only one firmware for a radio
        const QList<FirmwareCatalog::Entry> entries = _catalog->entries(SiKRadio, StableFirmware, DefaultVehicleFirmware, _bootloaderBoardID);
        if (entries.isEmpty()) {
            _errorCancel(tr("There is no firmware for this radio (board ID %1).").arg(_bootloaderBoardID));
            return;
        }
        prepareFirmware(entries.first().url);
    }
}

/// @brief Begins the process of downloading the selected firmware file.
void FirmwareUpgradeController::_downloadFirmware(void)
{
    if (_firmwareFilename.isEmpty()) {
        _errorCancel(tr("No firmware file selected"));
        return;
    }

    _abandonDownload();
    _discardPreparedFirmware();
    _setFlashState(FlashState::Downloading);

    const bool isRemote = _firmwareFilename.startsWith(QStringLiteral("http"), Qt::CaseInsensitive);
    if (isRemote) {
        _appendStatusLog(tr("Downloading firmware from %1").arg(_firmwareFilename));
    } else {
        _appendStatusLog(tr("Using firmware file %1").arg(_firmwareFilename));
    }

    QGCFileDownload* downloader = new QGCFileDownload(this);
    _activeDownloader = downloader;
    connect(downloader, &QGCFileDownload::finished, downloader, &QObject::deleteLater);
    connect(downloader, &QGCFileDownload::finished, this, [this, downloader](bool success, const QString& localFile, const QString& errorMsg) {
        // An abandoned download still finishes
        if (downloader == _activeDownloader) {
            _firmwareDownloadComplete(success, localFile, errorMsg);
        }
    });
    connect(downloader, &QGCFileDownload::downloadProgress, this, &FirmwareUpgradeController::_firmwareDownloadProgress);
    if (!downloader->start(_firmwareFilename)) {
        downloader->deleteLater();
        _activeDownloader = nullptr;
        _errorCancel(downloader->errorString());
        return;
    }
}

/// @brief Updates the progress indicator while downloading
void FirmwareUpgradeController::_firmwareDownloadProgress(qint64 curr, qint64 total)
{
    // Take care of cases where 0 / 0 is emitted as error return value
    if (total > 0) {
        _setProgress(static_cast<double>(curr) / static_cast<double>(total));
    }
}

/// @brief Called when the firmware download completes.
void FirmwareUpgradeController::_firmwareDownloadComplete(bool success, const QString& localFile, const QString& errorMsg)
{
    _activeDownloader = nullptr;

    if (success) {
        _setFlashState(FlashState::CheckingFirmware);

        const bool isRemote = _firmwareFilename.startsWith(QStringLiteral("http"), Qt::CaseInsensitive);
        if (isRemote) {
            _appendStatusLog(tr("Download complete"));
        }

        if (!sikRadio() && localFile.endsWith(QStringLiteral(".ihx"), Qt::CaseInsensitive)) {
            // The file does not state a board, so nothing would be wrong with it until the board was erased
            _errorCancel(tr("This is firmware for a SiK radio. It can't be installed on a flight controller."));
            return;
        }

        _image = new FirmwareImage(this);
        FirmwareImage* const image = _image;

        // The last status before a failed load says what is wrong with the file
        QString lastStatus;
        connect(image, &FirmwareImage::statusMessage, this, &FirmwareUpgradeController::_status);
        const QMetaObject::Connection lastStatusConnection = connect(image, &FirmwareImage::statusMessage, this, [&lastStatus](const QString& status) { lastStatus = status; });
        const bool loaded = image->load(localFile, _bootloaderBoardID);
        disconnect(lastStatusConnection);

        if (!loaded) {
            _errorCancel(tr("Image load failed"), lastStatus);
            return;
        }

        if (_bootloaderBoardFlashSize != 0 && image->imageSize() > _bootloaderBoardFlashSize) {
            _errorCancel(tr("Image size of %1 is too large for board flash size %2").arg(image->imageSize()).arg(_bootloaderBoardFlashSize));
            return;
        }

        emit preparedFirmwareChanged();
        _setFlashState(FlashState::FirmwareReady);
    } else {
        _errorCancel(errorMsg.isEmpty() ? tr("Download failed") : errorMsg);
    }
}

void FirmwareUpgradeController::flashPreparedFirmware()
{
    if (_flashState != FlashState::FirmwareReady) {
        qCWarning(FirmwareUpgradeControllerLog) << "No firmware is ready to flash";
        return;
    }
    _setFlashState(FlashState::StartingFlash);
    _threadController->flash(_image);
}

/// @brief Signals completion of one of the specified bootloader commands. Moves the state machine to the
///         appropriate next step.
void FirmwareUpgradeController::_flashComplete(void)
{
    if (!flashActive()) {
        return;
    }
    if (_image) {
        _image->cacheMetaData();
    }
    _discardPreparedFirmware();
    _bootloaderFound = false;
    _setFlashState(FlashState::Complete);

    _appendStatusLog(tr("Upgrade complete"), true);
    emit flashComplete();
    LinkManager::instance()->setConnectionsAllowed();
}

void FirmwareUpgradeController::_error(const QString& errorString)
{
    if (!flashActive()) {
        // Crossed with a cancel
        return;
    }
    _errorCancel(tr("Error: %1").arg(errorString), errorString);
}

void FirmwareUpgradeController::_status(const QString& statusString)
{
    _appendStatusLog(statusString);
}

/// @brief Updates the progress bar from long running bootloader commands
void FirmwareUpgradeController::_updateProgress(int curr, int total)
{
    // Take care of cases where 0 / 0 is emitted as error return value
    if (total > 0) {
        _setProgress(static_cast<double>(curr) / static_cast<double>(total));
    }
}

/// @brief Moves the progress bar ahead on tick while erasing the board
void FirmwareUpgradeController::_eraseProgressTick(void)
{
    _eraseTickCount++;
    _setProgress(qMin(1.0, static_cast<double>(_eraseTickCount * _eraseTickMsec) / _eraseTotalMsec));
}

void FirmwareUpgradeController::_appendStatusLog(const QString& text, bool critical)
{
    qCDebug(FirmwareUpgradeControllerLog) << text;
    emit statusMessage(text, critical);
}

void FirmwareUpgradeController::_errorCancel(const QString& msg, const QString& reason)
{
    _appendStatusLog(msg, false);
    if (_bootloaderFound && (_flashState == FlashState::Downloading || _flashState == FlashState::CheckingFirmware)) {
        // The board did not take part in this, so it can wait for another try
        _abandonDownload();
        _discardPreparedFirmware();
    } else {
        _appendStatusLog(tr("Upgrade cancelled"), true);
        _stopUpgrade();
        LinkManager::instance()->setConnectionsAllowed();
    }
    _errorString = reason.isEmpty() ? msg : reason;
    _setFlashState(FlashState::Failed);
    emit error();
}

void FirmwareUpgradeController::_eraseStarted(void)
{
    // We set up our own progress bar for erase since the erase command does not provide one
    _eraseTickCount = 0;
    _eraseTimer.start(_eraseTickMsec);
    _enterFlashState(FlashState::Erasing);
}

void FirmwareUpgradeController::_eraseComplete(void)
{
    _eraseTimer.stop();
}

void FirmwareUpgradeController::setSelectedStack(AutoPilotStackType_t stack)
{
    if (_selectedStack != stack) {
        _selectedStack = stack;
        _updateReleases();
    }
}

void FirmwareUpgradeController::_updateReleases()
{
    const auto hasFirmware = [this](AutoPilotStackType_t stack) {
        if (!stackSupported(stack)) {
            return false;
        }
        for (const FirmwareBuildType_t buildType : kDownloadedBuildTypes) {
            for (int vehicleType = CopterFirmware; vehicleType <= DefaultVehicleFirmware; vehicleType++) {
                if (!_catalog->entries(stack, buildType, static_cast<FirmwareVehicleType_t>(vehicleType), _bootloaderBoardID).isEmpty()) {
                    return true;
                }
            }
        }
        return false;
    };
    const bool px4Available = hasFirmware(AutoPilotStackPX4);
    const bool arduPilotAvailable = stackSupported(AutoPilotStackAPM) && (!_catalog->arduPilotManifestKnown() || hasFirmware(AutoPilotStackAPM));
    if (px4Available != _px4Available || arduPilotAvailable != _arduPilotAvailable) {
        _px4Available = px4Available;
        _arduPilotAvailable = arduPilotAvailable;
        // Can select another stack, which updates the releases
        emit availableStacksChanged();
    }

    _releases.clear();
    if (_singleFirmwareMode) {
        const QVariantMap build{{"name", QString()}, {"platform", QString()}, {"version", QString()}, {"olderThanStable", false}, {"url", _singleFirmwareURL}};
        _releases.append(QVariantMap{{"buildType", StableFirmware}, {"builds", QVariantList{build}}, {"bestBuild", 0}});
    } else if (stackSupported(_selectedStack)) {
        for (const FirmwareBuildType_t buildType : kDownloadedBuildTypes) {
            _releases.append(_release(buildType));
        }
    }
    // Tests must not depend on the servers
    if (_bootloaderFound && !sikRadio() && _selectedStack == AutoPilotStackAPM && !_singleFirmwareMode && !QGC::runningUnitTests()) {
        _catalog->downloadArduPilotNotes(_selectedVehicleType());
    }
    _updateReleaseNotes();
    emit releasesChanged();
}

void FirmwareUpgradeController::_updateReleaseNotes()
{
    const FirmwareVehicleType_t vehicleType = _selectedVehicleType();

    _releaseNotes.clear();
    for (const QVariant& value : std::as_const(_releases)) {
        const QVariantMap release = value.toMap();
        if (_singleFirmwareMode || release["buildType"].toInt() == DeveloperFirmware) {
            continue;
        }
        const QVariantList builds = release["builds"].toList();
        for (const QVariant& build : builds) {
            const QString version = build.toMap()["version"].toString();
            if (version.isEmpty() || _releaseNotes.contains(version)) {
                continue;
            }
            const FirmwareCatalog::ReleaseNotes notes = _catalog->releaseNotes(_selectedStack, vehicleType, version);
            _releaseNotes.insert(version, QVariantMap{{"text", notes.text}, {"richText", notes.richText}, {"url", notes.url}});
        }
    }
    _downloadingReleaseNotes = _selectedStack == AutoPilotStackAPM && _catalog->downloadingArduPilotNotes(vehicleType);
    emit releaseNotesChanged();
}

FirmwareUpgradeController::FirmwareVehicleType_t FirmwareUpgradeController::_selectedVehicleType() const
{
    return _selectedStack == AutoPilotStackAPM ? static_cast<FirmwareVehicleType_t>(_apmVehicleTypeSetting->rawValue().toInt()) : DefaultVehicleFirmware;
}

QVariantMap FirmwareUpgradeController::_release(FirmwareBuildType_t buildType) const
{
    const QList<FirmwareCatalog::Entry> entries = _catalog->entries(_selectedStack, buildType, _selectedVehicleType(), _bootloaderBoardID);
    const QString description = _boardInfo.description();

    QVariantList builds;
    int bestBuild = entries.size() == 1 ? 0 : -1;
    for (const FirmwareCatalog::Entry& entry : entries) {
        if (bestBuild == -1 && description.endsWith(QStringLiteral("-BL")) && entry.bootloaderNames.contains(description)) {
            bestBuild = static_cast<int>(builds.size());
        }
        const bool nameShared = std::ranges::count(entries, entry.boardName, &FirmwareCatalog::Entry::boardName) > 1;
        builds.append(QVariantMap{
            {"name", nameShared ? QStringLiteral("%1 (%2)").arg(entry.boardName, entry.platform) : entry.boardName},
            {"platform", entry.platform},
            {"version", entry.version},
            {"olderThanStable", entry.olderThanStable},
            {"url", entry.url},
        });
    }
    return {{"buildType", buildType}, {"builds", builds}, {"bestBuild", bestBuild}};
}

bool FirmwareUpgradeController::downloadingFirmwareList() const
{
    return _catalog->downloadingArduPilotManifest();
}
