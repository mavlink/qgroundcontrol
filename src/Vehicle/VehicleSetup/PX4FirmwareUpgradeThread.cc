#include "PX4FirmwareUpgradeThread.h"

#include <algorithm>

#include <QtCore/QThread>
#include <QtCore/QVariantMap>

#include "Bootloader.h"
#include "FirmwareImage.h"
#include "QGCLoggingCategory.h"
#include "SerialPortManager.h"

QGC_LOGGING_CATEGORY(PX4FirmwareUpgradeThreadLog, "Vehicle.VehicleSetup.PX4FirmwareUpgradeThread")
QGC_LOGGING_CATEGORY(PX4FirmwareUpgradeThreadVerboseLog, "Vehicle.VehicleSetup.PX4FirmwareUpgradeThread.Verbose")
#include <QtCore/QTimer>

PX4FirmwareUpgradeThreadWorker::PX4FirmwareUpgradeThreadWorker(PX4FirmwareUpgradeThreadController* controller)
    : _controller(controller)
{
    connect(_controller, &PX4FirmwareUpgradeThreadController::_initThreadWorker, this, &PX4FirmwareUpgradeThreadWorker::_init);
    connect(_controller, &PX4FirmwareUpgradeThreadController::_startFindBoardLoopOnThread, this, &PX4FirmwareUpgradeThreadWorker::_startFindBoardLoop);
    connect(_controller, &PX4FirmwareUpgradeThreadController::_flashOnThread, this, &PX4FirmwareUpgradeThreadWorker::_flash);
    connect(_controller, &PX4FirmwareUpgradeThreadController::_rebootOnThread, this, &PX4FirmwareUpgradeThreadWorker::_reboot);
    connect(_controller, &PX4FirmwareUpgradeThreadController::_cancel, this, &PX4FirmwareUpgradeThreadWorker::_cancel);
    connect(_controller, &PX4FirmwareUpgradeThreadController::_setTargetPortOnThread, this, &PX4FirmwareUpgradeThreadWorker::_setTargetPort);
}

PX4FirmwareUpgradeThreadWorker::~PX4FirmwareUpgradeThreadWorker()
{
    // The user can leave while a board waits in its bootloader
    _releaseBootloader();
}

void PX4FirmwareUpgradeThreadWorker::_releaseBootloader()
{
    if (_bootloader) {
        _bootloader->reboot();
        _bootloader->close();
        delete _bootloader;
        _bootloader = nullptr;
    }
}

void PX4FirmwareUpgradeThreadWorker::_init(void)
{
    // We create the timers here so that they are on the right thread

    _findBoardTimer = new QTimer(this);
    _findBoardTimer->setSingleShot(true);
    _findBoardTimer->setInterval(500);
    connect(_findBoardTimer, &QTimer::timeout, this, &PX4FirmwareUpgradeThreadWorker::_findBoardOnce);
}

void PX4FirmwareUpgradeThreadWorker::_cancel(void)
{
    qCDebug(PX4FirmwareUpgradeThreadVerboseLog) << "_cancel";
    _targetSystemLocation.clear();
    _targetSerialNumber.clear();
    _targetSeenAtLeastOnce = false;
    _ignoredPorts.clear();
    _foundBoard = false;
    _releaseBootloader();
    if (_findBoardTimer && !_findBoardTimer->isActive()) {
        _findBoardTimer->start();
    }
}

void PX4FirmwareUpgradeThreadWorker::_startFindBoardLoop(void)
{
    _foundBoard = false;
    _findBoardFirstAttempt = true;
    _targetSystemLocation.clear();
    _targetSerialNumber.clear();
    _targetSeenAtLeastOnce = false;
    _ignoredPorts.clear();
    _findBoardOnce();
}

void PX4FirmwareUpgradeThreadWorker::_resumeDiscovery(void)
{
    _targetSystemLocation.clear();
    _targetSerialNumber.clear();
    _targetSeenAtLeastOnce = false;
    _ignoredPorts.clear();
    _foundBoard = false;
    if (_findBoardTimer && !_findBoardTimer->isActive()) {
        _findBoardTimer->start();
    }
}

void PX4FirmwareUpgradeThreadWorker::_setTargetPort(int attempt, const QString& systemLocation)
{
    _attempt = attempt;
    qCDebug(PX4FirmwareUpgradeThreadLog) << "_setTargetPort" << systemLocation;
    _targetSystemLocation = systemLocation;
    _targetSerialNumber.clear();
    _targetSeenAtLeastOnce = false;
    _foundBoard = false;
    _ignoredPorts.clear();

    bool currentlyVisible = false;
    bool currentlyInBootloader = false;
    for (const QGCSerialPortInfo& info : QGCSerialPortInfo::availablePorts()) {
        if (info.systemLocation() == systemLocation) {
            currentlyVisible = true;
            // Capture serial number so we can find the board across a path change
            // when it re-enumerates as a bootloader on a different /dev/ttyACM*.
            _targetSerialNumber = info.serialNumber();
            // If the descriptor already looks like a bootloader, skip the unplug-replug
            // dance and handshake immediately on the next poll.
            currentlyInBootloader = info.description().contains(QStringLiteral("BL")) || info.description().contains(QStringLiteral("Bootloader"), Qt::CaseInsensitive);
        } else {
            // Remember which ports were already there so we don't accidentally attach
            // to one of them via the canFlash() fallback after the target disappears.
            _ignoredPorts.insert(info.systemLocation());
        }
    }
    _findBoardFirstAttempt = currentlyVisible && !currentlyInBootloader;
}

bool PX4FirmwareUpgradeThreadWorker::_isDuplicatePort(const QString& systemLocation, const QStringList& systemLocations)
{
    const QString ttyPrefix = QStringLiteral("/dev/tty.");
    return systemLocation.startsWith(ttyPrefix) && systemLocations.contains(QStringLiteral("/dev/cu.") + systemLocation.sliced(ttyPrefix.size()));
}

QVariantList PX4FirmwareUpgradeThreadWorker::_buildPortDescriptors() const
{
    QVariantList list;
    QSet<QString> seenDevices;
    const QList<QGCSerialPortInfo> ports = QGCSerialPortInfo::availablePorts();
    QStringList systemLocations;
    for (const QGCSerialPortInfo& info : ports) {
        systemLocations.append(info.systemLocation());
    }

    for (const QGCSerialPortInfo& info : ports) {
        if (_isDuplicatePort(info.systemLocation(), systemLocations)) {
            continue;
        }

        QGCSerialPortInfo::BoardType_t boardType;
        QString boardName;
        const bool recognized = info.getBoardInfo(boardType, boardName);

        QVariantMap entry;
        entry["systemLocation"] = info.systemLocation();
        entry["portName"] = info.portName();
        entry["description"] = info.description();
        entry["manufacturer"] = info.manufacturer();
        entry["boardType"] = static_cast<int>(recognized ? boardType : QGCSerialPortInfo::BoardTypeUnknown);
        entry["boardName"] = recognized ? boardName : QString();
        entry["recognized"] = recognized;
        // Firmware can give a board several ports. Radios have one, but many of them share a serial number.
        entry["primary"] = (recognized && boardType == QGCSerialPortInfo::BoardTypeSiKRadio) ||
            SerialPortManager::isPrimaryInterface({.physicalDeviceId = SerialPortManager::physicalDeviceId(info)}, seenDevices);

        QString display = info.portName();
        if (!info.description().isEmpty()) {
            display += QStringLiteral(" — ") + info.description();
        }
        if (recognized && !boardName.isEmpty()) {
            display += QStringLiteral(" [") + boardName + QStringLiteral("]");
        }
        entry["displayName"] = display;

        list.append(entry);
    }

    return list;
}

void PX4FirmwareUpgradeThreadWorker::_findBoardOnce(void)
{
    qCDebug(PX4FirmwareUpgradeThreadVerboseLog) << "_findBoardOnce";

    emit portsAvailable(_buildPortDescriptors());

    if (_targetSystemLocation.isEmpty()) {
        _findBoardTimer->start();
        return;
    }

    QGCSerialPortInfo targetPort;
    QGCSerialPortInfo::BoardType_t boardType = QGCSerialPortInfo::BoardTypeUnknown;
    QString boardName;
    bool foundTarget = false;
    const QList<QGCSerialPortInfo> ports = QGCSerialPortInfo::availablePorts();

    // A port which went away was unplugged, and can come back as the bootloader of a board with several ports
    _ignoredPorts.removeIf([&ports](const QString& ignored) { return std::ranges::find(ports, ignored, &QGCSerialPortInfo::systemLocation) == ports.cend(); });

    const bool targetPresent = std::ranges::find(ports, _targetSystemLocation, &QGCSerialPortInfo::systemLocation) != ports.cend();

    for (const QGCSerialPortInfo& info : ports) {
        qCDebug(PX4FirmwareUpgradeThreadVerboseLog) << "Serial Port --------------";
        qCDebug(PX4FirmwareUpgradeThreadVerboseLog) << "\tport name:" << info.portName();
        qCDebug(PX4FirmwareUpgradeThreadVerboseLog) << "\tdescription:" << info.description();
        qCDebug(PX4FirmwareUpgradeThreadVerboseLog) << "\tsystem location:" << info.systemLocation();
        qCDebug(PX4FirmwareUpgradeThreadVerboseLog) << "\tvendor ID:" << info.vendorIdentifier();
        qCDebug(PX4FirmwareUpgradeThreadVerboseLog) << "\tproduct ID:" << info.productIdentifier();

        const bool candidate = !targetPresent && !_ignoredPorts.contains(info.systemLocation());
        bool match = (info.systemLocation() == _targetSystemLocation);
        // Devices of a kind can share their serial number, so it only counts once the chosen port is gone
        if (!match && candidate && !_targetSerialNumber.isEmpty() && !info.serialNumber().isEmpty()) {
            match = (info.serialNumber() == _targetSerialNumber);
        }
        // After we've seen the target at least once and it's now gone, accept any
        // recognized flashable port that wasn't already there at click time —
        // covers a board re-enumerating as a bootloader at a different /dev/ttyACM*
        // path with a different VID/PID, while not attaching to other unrelated
        // flashable devices that were already plugged in.
        if (!match && candidate && _targetSeenAtLeastOnce && !_foundBoard && info.canFlash()) {
            match = true;
        }

        if (match) {
            targetPort = info;
            info.getBoardInfo(boardType, boardName);
            foundTarget = true;
            break;
        }
    }

    if (foundTarget) {
        if (!_foundBoard) {
            _foundBoard = true;
            _targetSeenAtLeastOnce = true;
            _foundBoardPortInfo = targetPort;
            if (_targetSerialNumber.isEmpty() && !targetPort.serialNumber().isEmpty()) {
                _targetSerialNumber = targetPort.serialNumber();
            }
            emit foundBoard(_attempt, _findBoardFirstAttempt, targetPort, boardType, boardName);
            if (!_findBoardFirstAttempt) {
                _bootloader = new Bootloader(boardType == QGCSerialPortInfo::BoardTypeSiKRadio, this);
                connect(_bootloader, &Bootloader::updateProgress, this, &PX4FirmwareUpgradeThreadWorker::_updateProgress);

                if (_bootloader->open(targetPort.portName())) {
                    uint32_t bootloaderVersion;
                    uint32_t boardId;
                    uint32_t flashSize;
                    if (_bootloader->getBoardInfo(bootloaderVersion, boardId, flashSize)) {
                        emit foundBoardInfo(_attempt, static_cast<int>(bootloaderVersion), static_cast<int>(boardId), static_cast<int>(flashSize));
                    } else {
                        emit error(_attempt, _bootloader->errorString());
                    }
                } else {
                    emit error(_attempt, _bootloader->errorString());
                }
                return;
            }
        }
    } else {
        if (_foundBoard) {
            _foundBoard = false;
            qCDebug(PX4FirmwareUpgradeThreadLog) << "Target port gone";
            emit boardGone(_attempt);
        }
    }

    _findBoardFirstAttempt = false;
    _findBoardTimer->start();
}

void PX4FirmwareUpgradeThreadWorker::_reboot(void)
{
    _bootloader->reboot();
}

void PX4FirmwareUpgradeThreadWorker::_flash(void)
{
    qCDebug(PX4FirmwareUpgradeThreadLog) << "PX4FirmwareUpgradeThreadWorker::_flash";

    if (!_bootloader) {
        // The bootloader was closed by a cancel which crossed with the signal that it was found
        qCDebug(PX4FirmwareUpgradeThreadLog) << "_flash: bootloader gone, aborting";
        emit error(_attempt, tr("Bootloader not found"));
        _resumeDiscovery();
        return;
    }

    if (!_bootloader->initFlashSequence()) {
        goto Error;
    }

    if (!_erase()) {
        goto Error;
    }

    emit programStarted();
    emit status(tr("Programming new version..."));

    if (_bootloader->program(_controller->image())) {
        qCDebug(PX4FirmwareUpgradeThreadLog) << "Program complete";
    } else {
        qCDebug(PX4FirmwareUpgradeThreadLog) << "Program failed:" << _bootloader->errorString();
        goto Error;
    }

    emit verifyStarted();
    emit status(tr("Verifying program..."));

    if (_bootloader->verify(_controller->image())) {
        qCDebug(PX4FirmwareUpgradeThreadLog) << "Verify complete";
    } else {
        qCDebug(PX4FirmwareUpgradeThreadLog) << "Verify failed:" << _bootloader->errorString();
        goto Error;
    }

    emit rebootStarted();
    emit status(tr("Rebooting board"));
    _releaseBootloader();

    emit flashComplete();

    _resumeDiscovery();
    return;

Error:
    emit error(_attempt, _bootloader->errorString());
    _releaseBootloader();
    _resumeDiscovery();
}

bool PX4FirmwareUpgradeThreadWorker::_erase(void)
{
    qCDebug(PX4FirmwareUpgradeThreadLog) << "PX4FirmwareUpgradeThreadWorker::_erase";

    emit eraseStarted();
    emit status(tr("Erasing previous program..."));

    if (_bootloader->erase()) {
        qCDebug(PX4FirmwareUpgradeThreadLog) << "Erase complete";
        emit status(tr("Erase complete"));
        emit eraseComplete();
        return true;
    } else {
        qCDebug(PX4FirmwareUpgradeThreadLog) << "Erase failed:" << _bootloader->errorString();
        return false;
    }
}

PX4FirmwareUpgradeThreadController::PX4FirmwareUpgradeThreadController(QObject* parent)
    : QObject(parent)
{
    _worker = new PX4FirmwareUpgradeThreadWorker(this);
    _workerThread = new QThread(this);
    _worker->moveToThread(_workerThread);
    connect(_workerThread, &QThread::finished, _worker, &QObject::deleteLater);

    connect(_worker, &PX4FirmwareUpgradeThreadWorker::updateProgress, this, &PX4FirmwareUpgradeThreadController::_updateProgress);
    connect(_worker, &PX4FirmwareUpgradeThreadWorker::foundBoard, this, &PX4FirmwareUpgradeThreadController::_foundBoard);
    connect(_worker, &PX4FirmwareUpgradeThreadWorker::noBoardFound, this, &PX4FirmwareUpgradeThreadController::_noBoardFound);
    connect(_worker, &PX4FirmwareUpgradeThreadWorker::boardGone, this, &PX4FirmwareUpgradeThreadController::_boardGone);
    connect(_worker, &PX4FirmwareUpgradeThreadWorker::foundBoardInfo, this, &PX4FirmwareUpgradeThreadController::_foundBoardInfo);
    connect(_worker, &PX4FirmwareUpgradeThreadWorker::error, this, &PX4FirmwareUpgradeThreadController::_error);
    connect(_worker, &PX4FirmwareUpgradeThreadWorker::status, this, &PX4FirmwareUpgradeThreadController::_status);
    connect(_worker, &PX4FirmwareUpgradeThreadWorker::eraseStarted, this, &PX4FirmwareUpgradeThreadController::_eraseStarted);
    connect(_worker, &PX4FirmwareUpgradeThreadWorker::eraseComplete, this, &PX4FirmwareUpgradeThreadController::_eraseComplete);
    connect(_worker, &PX4FirmwareUpgradeThreadWorker::programStarted, this, &PX4FirmwareUpgradeThreadController::programStarted);
    connect(_worker, &PX4FirmwareUpgradeThreadWorker::verifyStarted, this, &PX4FirmwareUpgradeThreadController::verifyStarted);
    connect(_worker, &PX4FirmwareUpgradeThreadWorker::rebootStarted, this, &PX4FirmwareUpgradeThreadController::rebootStarted);
    connect(_worker, &PX4FirmwareUpgradeThreadWorker::flashComplete, this, &PX4FirmwareUpgradeThreadController::_flashComplete);
    connect(_worker, &PX4FirmwareUpgradeThreadWorker::portsAvailable, this, &PX4FirmwareUpgradeThreadController::_portsAvailable);

    _workerThread->start();

    emit _initThreadWorker();
}

PX4FirmwareUpgradeThreadController::~PX4FirmwareUpgradeThreadController()
{
    _workerThread->quit();
    _workerThread->wait();

    delete _workerThread;
}

void PX4FirmwareUpgradeThreadController::startFindBoardLoop(void)
{
    qCDebug(PX4FirmwareUpgradeThreadLog) << "PX4FirmwareUpgradeThreadController::findBoard";
    emit _startFindBoardLoopOnThread();
}

void PX4FirmwareUpgradeThreadController::cancel(void)
{
    qCDebug(PX4FirmwareUpgradeThreadLog) << "PX4FirmwareUpgradeThreadController::cancel";
    _attempt++;
    emit _cancel();
}

void PX4FirmwareUpgradeThreadController::flash(const FirmwareImage* image)
{
    _image = image;
    emit _flashOnThread();
}
