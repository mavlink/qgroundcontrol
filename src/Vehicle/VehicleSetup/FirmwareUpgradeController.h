#pragma once

#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtQmlIntegration/qqmlintegration.h>

#include "QGCSerialPortInfo.h"

class QGCFileDownload;

class PX4FirmwareUpgradeThread;
class PX4FirmwareUpgradeThreadController;
class FirmwareCatalog;
class FirmwareImage;
class Fact;

/// Supported firmware types. If you modify these you will need to update the qml file as well.

// Firmware Upgrade MVC Controller for FirmwareUpgrade.qml.
class FirmwareUpgradeController : public QObject
{
    Q_OBJECT
    QML_ELEMENT
#ifdef QGC_UNITTEST_BUILD
    friend class FirmwareUpgradeControllerTest;  // Unit test
    friend class FirmwareUpgradeUITest;          // Unit test
#endif
public:
    typedef enum
    {
        AutoPilotStackPX4 = 0,
        AutoPilotStackAPM,
        SiKRadio
    } AutoPilotStackType_t;

    typedef enum
    {
        StableFirmware = 0,
        BetaFirmware,
        DeveloperFirmware,
        CustomFirmware
    } FirmwareBuildType_t;

    typedef enum
    {
        CopterFirmware = 0,
        HeliFirmware,
        PlaneFirmware,
        RoverFirmware,
        SubFirmware,
        DefaultVehicleFirmware
    } FirmwareVehicleType_t;

    /// Where the upgrade is. Progress restarts at zero for each state which reports it.
    enum class FlashState
    {
        Idle,                  ///< Looking for ports, no upgrade started
        WaitingForBootloader,  ///< A port was chosen, its board has not answered from the bootloader yet
        SelectingFirmware,     ///< The board is known and waits for the choice of firmware. A radio passes straight on.
        Downloading,
        CheckingFirmware,
        FirmwareReady,  ///< The firmware was checked against the board, nothing has been written
        StartingFlash,  ///< The flash was sent to the board, the old firmware is still intact
        Erasing,        ///< From here on the old firmware is gone
        Programming,
        Verifying,
        Rebooting,
        Complete,
        Failed  ///< See failedState and errorString
    };

    Q_ENUM(FlashState)
    Q_ENUM(AutoPilotStackType_t)
    Q_ENUM(FirmwareBuildType_t)
    Q_ENUM(FirmwareVehicleType_t)

    FirmwareUpgradeController(void);
    ~FirmwareUpgradeController();

    /// Whether to download what the firmware servers offer. On unless a test run turns it off.
    static void setCatalogDownloadsEnabled(bool enabled) { _catalogDownloadsEnabled = enabled; }

    // clang-format off
    Q_PROPERTY(QVariantList         availablePorts            MEMBER _availablePorts                    NOTIFY availablePortsChanged)
    Q_PROPERTY(FlashState           flashState                READ   flashState                         NOTIFY flashStateChanged)
    Q_PROPERTY(bool                 flashActive               READ   flashActive                        NOTIFY flashStateChanged)
    Q_PROPERTY(bool                 cancellable               READ   cancellable                        NOTIFY flashStateChanged)
    Q_PROPERTY(FlashState           failedState               READ   failedState                        NOTIFY flashStateChanged)
    Q_PROPERTY(QString              errorString               READ   errorString                        NOTIFY flashStateChanged)
    Q_PROPERTY(double               progress                  READ   progress                           NOTIFY progressChanged)

    Q_PROPERTY(QString              boardPort                 READ   boardPort                          NOTIFY boardFound)
    Q_PROPERTY(QString              boardType                 MEMBER _boardTypeName                     NOTIFY boardFound)
    Q_PROPERTY(bool                 sikRadio                  READ   sikRadio                           NOTIFY boardFound)
    /// The board is running its firmware, so it has to be plugged in again to get to its bootloader
    Q_PROPERTY(bool                 replugRequired            MEMBER _replugRequired                    NOTIFY boardFound)
    /// The board waits in its bootloader, so firmware can be chosen for it. Still true after a download which failed.
    Q_PROPERTY(bool                 boardConnected            READ   boardConnected                     NOTIFY flashStateChanged)
    Q_PROPERTY(quint32              boardId                   MEMBER _bootloaderBoardID                 NOTIFY flashStateChanged)

    /// The build offers one firmware of its own instead of the flight stacks
    Q_PROPERTY(bool                 singleFirmwareMode        MEMBER _singleFirmwareMode                CONSTANT)
    Q_PROPERTY(AutoPilotStackType_t selectedStack             READ   selectedStack WRITE setSelectedStack NOTIFY releasesChanged)
    /// Whether the flight stack has firmware for the board. True for ArduPilot until its list is known.
    Q_PROPERTY(bool                 px4Available              MEMBER _px4Available                      NOTIFY availableStacksChanged)
    Q_PROPERTY(bool                 arduPilotAvailable        MEMBER _arduPilotAvailable                NOTIFY availableStacksChanged)
    Q_PROPERTY(bool                 downloadingFirmwareList   READ   downloadingFirmwareList            NOTIFY downloadingFirmwareListChanged)
    /// What the selected stack offers for the board, one entry for each FirmwareBuildType_t which can be downloaded:
    ///     buildType
    ///     builds      [{ name, platform, version, olderThanStable, url }], several if boards share the board id, empty if
    ///                 there is none. The platform tells them apart.
    ///     bestBuild   Index of the build for this board, -1 if the user has to tell
    Q_PROPERTY(QVariantList         releases                  MEMBER _releases                          NOTIFY releasesChanged)
    /// Notes for the versions in releases, by version: { text, richText, url }. There are none for developer builds.
    Q_PROPERTY(QVariantMap          releaseNotes              MEMBER _releaseNotes                      NOTIFY releaseNotesChanged)
    Q_PROPERTY(bool                 downloadingReleaseNotes   MEMBER _downloadingReleaseNotes           NOTIFY releaseNotesChanged)

    /// Url or file name of the firmware which was chosen last
    Q_PROPERTY(QString              firmwareSource            READ   firmwareSource                     NOTIFY flashStateChanged)
    /// What the firmware file states, once it was checked against the board
    Q_PROPERTY(QString              preparedFirmwareIdentity  READ   preparedFirmwareIdentity           NOTIFY preparedFirmwareChanged)
    /// Empty if the file does not state a version and ArduPilot does not list its commit
    Q_PROPERTY(QString              preparedFirmwareVersion   READ   preparedFirmwareVersion            NOTIFY preparedFirmwareChanged)
    Q_PROPERTY(quint32              preparedFirmwareSize      READ   preparedFirmwareSize               NOTIFY preparedFirmwareChanged)
    // clang-format on

    /// Starts searching for boards on the background thread
    Q_INVOKABLE void startBoardSearch(void);

    /// Selects which serial port to flash. The worker will wait for this port to be in bootloader mode and then handshake.
    Q_INVOKABLE void flashPort(const QString& systemLocation);

    /// Downloads the firmware and checks it against the board which is connected, up to FirmwareReady
    ///     @param source Url or file name
    Q_INVOKABLE void prepareFirmware(const QString& source);

    /// Returns to SelectingFirmware to choose other firmware for the board which is connected
    Q_INVOKABLE void chooseFirmware();

    /// Writes the firmware which is ready to the board
    Q_INVOKABLE void flashPreparedFirmware();

    /// Returns to Idle, also after the upgrade has ended. Does nothing once the flash was sent to the board, which cannot
    /// be interrupted.
    Q_INVOKABLE void cancel(void);

    // Property accessors

    FlashState flashState() const { return _flashState; }
    bool flashActive() const { return _flashState != FlashState::Idle && _flashState != FlashState::Complete && _flashState != FlashState::Failed; }
    bool cancellable() const { return flashActive() && _flashState < FlashState::StartingFlash; }
    /// The state which the upgrade failed in, Idle if it did not
    FlashState failedState() const { return _failedState; }
    /// Why the upgrade failed, empty if it did not
    QString errorString() const { return _errorString; }
    /// Progress of the current state, 0 to 1
    double progress() const { return _progress; }

    bool boardConnected() const { return _bootloaderFound; }
    QString firmwareSource() const { return _firmwareFilename; }
    QString preparedFirmwareIdentity() const;
    QString preparedFirmwareVersion() const;
    quint32 preparedFirmwareSize() const;

    bool downloadingFirmwareList() const;

    QString boardPort(void) { return _boardInfo.portName(); }
    bool sikRadio() const { return _boardType == QGCSerialPortInfo::BoardTypeSiKRadio; }

    AutoPilotStackType_t selectedStack() const { return _selectedStack; }
    void setSelectedStack(AutoPilotStackType_t stack);

signals:
    void boardFound(void);
    void boardGone(void);
    void flashComplete(void);
    void error(void);
    void flashStateChanged();
    void progressChanged();
    void preparedFirmwareChanged();
    /// Something for the log. critical: it should stand out
    void statusMessage(const QString& text, bool critical);
    void availableStacksChanged();
    void releasesChanged();
    void releaseNotesChanged();
    void downloadingFirmwareListChanged();
    void availablePortsChanged(void);

private slots:
    void _firmwareDownloadProgress(qint64 curr, qint64 total);
    void _firmwareDownloadComplete(bool success, const QString& localFile, const QString& errorMsg);
    void _foundBoard(bool firstAttempt, const QSerialPortInfo& portInfo, int boardType, QString boardName);
    void _boardGone(void);
    void _foundBoardInfo(int bootloaderVersion, int boardID, int flashSize);
    void _error(const QString& errorString);
    void _status(const QString& statusString);
    void _flashComplete(void);
    void _updateProgress(int curr, int total);
    void _eraseStarted(void);
    void _eraseComplete(void);
    void _enterFlashState(FlashState state);
    void _eraseProgressTick(void);
    void _updateReleases();
    void _updateReleaseNotes();
    void _portsAvailable(const QVariantList& ports);

private:
    /// Keeps LinkManager off the serial ports while a board is searched for and flashed
    void _suspendConnections();
    void _downloadFirmware(void);
    void _abandonDownload();
    void _discardPreparedFirmware();
    void _setFlashState(FlashState state);
    void _setProgress(double progress);
    /// @return true: the board is being written, so neither the firmware nor the port can change
    bool _flashing() const { return flashActive() && !cancellable(); }
    void _appendStatusLog(const QString& text, bool critical = false);
    /// Ends the upgrade as failed
    ///     @param reason What to report as errorString, if it says more than the log message
    void _errorCancel(const QString& msg, const QString& reason = QString());
    /// Releases the bootloader and everything the upgrade holds
    void _stopUpgrade();
    QVariantMap _release(FirmwareBuildType_t buildType) const;
    /// @return The kind of vehicle which firmware of the selected stack is for
    FirmwareVehicleType_t _selectedVehicleType() const;

    static inline bool _catalogDownloadsEnabled = true;

    QString _singleFirmwareURL;
    bool _singleFirmwareMode;
    FirmwareCatalog* _catalog;

    /// Information which comes back from the bootloader
    bool _bootloaderFound = false;       ///< true: we have received the foundBootloader signals
    uint32_t _bootloaderVersion;         ///< Bootloader version
    uint32_t _bootloaderBoardID = 0;     ///< Board ID
    uint32_t _bootloaderBoardFlashSize;  ///< Flash size in bytes of board

    QString _firmwareFilename;           ///< Image which we are going to flash to the board

    /// @brief Thread controller which is used to run bootloader commands on separate thread
    PX4FirmwareUpgradeThreadController* _threadController;

    static const int _eraseTickMsec = 500;     ///< Progress bar update tick time for erase
    static const int _eraseTotalMsec = 15000;  ///< Estimated amount of time erase takes
    int _eraseTickCount;                       ///< Number of ticks for erase progress update
    QTimer _eraseTimer;                        ///< Timer used to update progress bar for erase

    FlashState _flashState = FlashState::Idle;
    FlashState _failedState = FlashState::Idle;
    QString _errorString;
    double _progress = 0;

    QSerialPortInfo _boardInfo;
    QGCSerialPortInfo::BoardType_t _boardType = QGCSerialPortInfo::BoardTypeUnknown;
    QString _boardTypeName;
    bool _replugRequired = false;

    FirmwareImage* _image;  ///< Checked firmware. The worker thread reads it from StartingFlash on.

    AutoPilotStackType_t _selectedStack = AutoPilotStackPX4;
    bool _px4Available = false;
    bool _arduPilotAvailable = false;
    QVariantList _releases;
    QVariantMap _releaseNotes;
    bool _downloadingReleaseNotes = false;
    Fact* _apmVehicleTypeSetting;
    QVariantList _availablePorts;
    QPointer<QGCFileDownload> _activeDownloader;  ///< in-flight firmware download, aborted on cancel
};
