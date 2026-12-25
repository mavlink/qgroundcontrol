#pragma once

#include <QtCore/QObject>
#include <QtCore/QSet>
#include <QtCore/QTime>
#include <QtCore/QVariantList>

#include "QGCSerialPortInfo.h"

class PX4FirmwareUpgradeThreadController;
class Bootloader;
class FirmwareImage;
class QThread;
class QTimer;

/// @brief Used to run bootloader commands on a separate thread. These routines are mainly meant to to be called
///         internally by the PX4FirmwareUpgradeThreadController. Clients should call the various public methods
///         exposed by PX4FirmwareUpgradeThreadController.
///
class PX4FirmwareUpgradeThreadWorker : public QObject
{
    Q_OBJECT
#ifdef QGC_UNITTEST_BUILD
    friend class FirmwareUpgradeControllerTest;  // Unit test
#endif

public:
    PX4FirmwareUpgradeThreadWorker(PX4FirmwareUpgradeThreadController* controller);
    ~PX4FirmwareUpgradeThreadWorker();

signals:
    void updateProgress(int curr, int total);
    // attempt: what _setTargetPort was called with, as these can arrive after another port was chosen
    void foundBoard(int attempt, bool firstAttempt, const QGCSerialPortInfo& portInfo, int type, QString boardName);
    void noBoardFound(void);
    void boardGone(int attempt);
    void foundBoardInfo(int attempt, int bootloaderVersion, int boardID, int flashSize);
    void error(int attempt, const QString& errorString);
    void status(const QString& statusText);
    void eraseStarted(void);
    void eraseComplete(void);
    void programStarted();
    void verifyStarted();
    void rebootStarted();
    void flashComplete(void);
    void portsAvailable(const QVariantList& ports);

private slots:
    void _init(void);
    void _startFindBoardLoop(void);
    void _reboot(void);
    void _flash(void);
    void _findBoardOnce(void);
    void _updateProgress(int curr, int total) { emit updateProgress(curr, total); }
    void _cancel(void);
    void _setTargetPort(int attempt, const QString& systemLocation);

private:
    bool _erase(void);
    QVariantList _buildPortDescriptors() const;
    /// macOS lists a serial port twice, as cu.name and as tty.name
    /// @return true: the location is the tty one, and the cu one is there as well
    static bool _isDuplicatePort(const QString& systemLocation, const QStringList& systemLocations);
    void _resumeDiscovery(void);
    /// Restarts the board and lets go of its port
    void _releaseBootloader();

    PX4FirmwareUpgradeThreadController* _controller;

    Bootloader* _bootloader = nullptr;
    QTimer* _findBoardTimer = nullptr;
    QTime _elapsed;
    int _attempt = 0;
    bool _foundBoard = false;
    bool _findBoardFirstAttempt = true;     ///< true: target was already plugged in when user clicked Flash; user must unplug+replug
    bool _targetSeenAtLeastOnce = false;    ///< true: target was visible at some point — broaden match after disconnect
    QString _targetSystemLocation;          ///< empty: discovery only, no flash target chosen yet
    QString _targetSerialNumber;            ///< serial number captured when target was last seen
    QSet<QString> _ignoredPorts;            ///< ports present since click time (other than target) — never auto-match these
    QGCSerialPortInfo _foundBoardPortInfo;  ///< port info for found board
};

/// @brief Provides methods to interact with the bootloader. The commands themselves are signalled
///         across to PX4FirmwareUpgradeThreadWorker so that they run on the separate thread.
///
class PX4FirmwareUpgradeThreadController : public QObject
{
    Q_OBJECT
#ifdef QGC_UNITTEST_BUILD
    friend class FirmwareUpgradeControllerTest;  // Unit test
#endif

public:
    PX4FirmwareUpgradeThreadController(QObject* parent = nullptr);
    ~PX4FirmwareUpgradeThreadController(void);

    /// @brief Begins the process of searching for a supported board connected to any serial port. This will
    /// continue until cancelFind is called. Signals foundBoard and boardGone as boards come and go.
    void startFindBoardLoop(void);

    void cancel(void);

    /// @brief Sends a reboot command to the bootloader
    void reboot(void) { emit _rebootOnThread(); }

    void flash(const FirmwareImage* image);

    /// Tells the worker to flash a specific port (selected by the user) when it appears in bootloader mode.
    void setTargetPort(const QString& systemLocation) { emit _setTargetPortOnThread(++_attempt, systemLocation); }

    const FirmwareImage* image(void) { return _image; }

signals:
    void foundBoard(bool firstAttempt, const QGCSerialPortInfo& portInfo, int boardType, QString boardName);
    void noBoardFound(void);
    void boardGone(void);
    void foundBoardInfo(int bootloaderVersion, int boardID, int flashSize);
    void error(const QString& errorString);
    void status(const QString& status);
    void eraseStarted(void);
    void eraseComplete(void);
    void programStarted();
    void verifyStarted();
    void rebootStarted();
    void flashComplete(void);
    void updateProgress(int curr, int total);
    void portsAvailable(const QVariantList& ports);

    // Internal signals to communicate with thread worker
    void _initThreadWorker(void);
    void _startFindBoardLoopOnThread(void);
    void _rebootOnThread(void);
    void _flashOnThread(void);
    void _cancel(void);
    void _setTargetPortOnThread(int attempt, const QString& systemLocation);

private slots:
    // The worker can be busy with a board for seconds, and reports it although the user has cancelled since
    void _foundBoard(int attempt, bool firstAttempt, const QGCSerialPortInfo& portInfo, int type, QString name)
    {
        if (attempt == _attempt) {
            emit foundBoard(firstAttempt, portInfo, type, name);
        }
    }
    void _noBoardFound(void) { emit noBoardFound(); }
    void _boardGone(int attempt)
    {
        if (attempt == _attempt) {
            emit boardGone();
        }
    }
    void _foundBoardInfo(int attempt, int bootloaderVersion, int boardID, int flashSize)
    {
        if (attempt == _attempt) {
            emit foundBoardInfo(bootloaderVersion, boardID, flashSize);
        }
    }
    void _error(int attempt, const QString& errorString)
    {
        if (attempt == _attempt) {
            emit error(errorString);
        }
    }
    void _status(const QString& statusText) { emit status(statusText); }
    void _eraseStarted(void) { emit eraseStarted(); }
    void _eraseComplete(void) { emit eraseComplete(); }
    void _flashComplete(void) { emit flashComplete(); }
    void _portsAvailable(const QVariantList& ports) { emit portsAvailable(ports); }

private:
    void _updateProgress(int curr, int total) { emit updateProgress(curr, total); }

    PX4FirmwareUpgradeThreadWorker* _worker = nullptr;
    QThread* _workerThread = nullptr;  ///< Thread which PX4FirmwareUpgradeThreadWorker runs on

    const FirmwareImage* _image;
    int _attempt = 0;  ///< Counts the ports which were chosen and the cancels
};
