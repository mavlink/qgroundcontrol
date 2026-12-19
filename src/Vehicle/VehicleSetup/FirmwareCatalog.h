#pragma once

#include <QtCore/QHash>
#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QSet>
#include <QtCore/QString>
#include <QtCore/QStringList>

#include "FirmwareUpgradeController.h"

/// The firmware which can be downloaded for a board: PX4, ArduPilot and SiK radio firmware from their servers.
class FirmwareCatalog : public QObject
{
    Q_OBJECT
#ifdef QGC_UNITTEST_BUILD
    friend class FirmwareCatalogTest;            // Unit test
    friend class FirmwareUpgradeControllerTest;  // Unit test
    friend class FirmwareUpgradeUITest;          // Unit test
#endif

public:
    using Stack = FirmwareUpgradeController::AutoPilotStackType_t;
    using BuildType = FirmwareUpgradeController::FirmwareBuildType_t;
    using VehicleType = FirmwareUpgradeController::FirmwareVehicleType_t;

    struct Entry
    {
        Stack stack = FirmwareUpgradeController::AutoPilotStackPX4;
        BuildType buildType = FirmwareUpgradeController::StableFirmware;
        VehicleType vehicleType = FirmwareUpgradeController::DefaultVehicleFirmware;
        uint32_t boardId = 0;
        QString boardName = {};            ///< Not always unique: the builds with and without bdshot can share it. Only set for ArduPilot.
        QString platform = {};             ///< Tells apart the builds which share a board id. Only set for ArduPilot.
        QString version = {};              ///< Empty if the server does not tell
        QString commit = {};               ///< Full hash, only set for ArduPilot
        QString url = {};
        quint32 size = 0;                  ///< Image size in bytes, 0 if the server does not tell
        bool olderThanStable = false;      ///< A beta which the stable release has overtaken
        QStringList bootloaderNames = {};  ///< USB descriptions of the board's bootloader
        bool fmuv2 = false;
    };

    struct ReleaseNotes
    {
        QString text;           ///< Empty if there are none for the version
        bool richText = false;  ///< false: plain text
        QString url;            ///< Web page with the full notes
    };

    explicit FirmwareCatalog(QObject* parent = nullptr);

    void downloadPX4Versions();
    void downloadArduPilotManifest();
    bool downloadingArduPilotManifest() const { return _downloadingArduPilotManifest; }
    /// @return false: the ArduPilot firmware is not known, because the list is not there yet or could not be downloaded
    bool arduPilotManifestKnown() const { return !_arduPilotEntries.isEmpty(); }

    /// @return What can be installed, more than one if several builds share the board id
    QList<Entry> entries(Stack stack, BuildType buildType, VehicleType vehicleType, uint32_t boardId) const;

    /// @return Version of the latest PX4 release, empty if it is not known or for developer builds
    QString px4Version(BuildType buildType) const;
    bool px4BetaOlderThanStable() const;

    /// @param commit Hash which an ArduPilot firmware file states, can be abbreviated
    /// @return Version which was built from it for the board, empty if there is none or it is ambiguous
    QString arduPilotVersionForCommit(const QString& commit, uint32_t boardId) const;

    /// The notes of all versions are in one file per vehicle. Does nothing if it is already there or on its way.
    void downloadArduPilotNotes(VehicleType vehicleType);
    bool downloadingArduPilotNotes(VehicleType vehicleType) const;
    ReleaseNotes releaseNotes(Stack stack, VehicleType vehicleType, const QString& version) const;

    /// Orders versions such as "v1.18.0-rc2" and "4.7.4-beta1". A pre-release comes before its release.
    /// @return <0, 0 or >0
    static int compareVersions(const QString& left, const QString& right);

signals:
    void px4VersionsChanged();
    void arduPilotManifestChanged();
    void downloadingArduPilotManifestChanged();
    /// ArduPilot notes arrived or failed to, or their download started. PX4 notes come with px4VersionsChanged.
    void arduPilotNotesChanged();

private:
    void _px4ReleasesDownloadComplete(bool success, const QString& localFile, const QString& errorMsg);
    void _arduPilotManifestDownloadComplete(bool success, const QString& localFile, const QString& errorMsg);
    void _setDownloadingArduPilotManifest(bool downloading);
    void _arduPilotNotesDownloadComplete(const QString& folder, bool success, const QString& localFile, const QString& errorMsg);
    /// @return The part of an ArduPilot ReleaseNotes.txt which is about the version, empty if there is none
    static QString _arduPilotNotesForVersion(const QString& allNotes, const QString& version);

    QList<Entry> _arduPilotEntries;
    QString _px4StableVersion;
    QString _px4BetaVersion;
    bool _downloadingArduPilotManifest = false;
    QHash<QString, QString> _px4Notes;         ///< Markdown by version
    QHash<QString, QString> _arduPilotNotes;   ///< Notes of all versions, by the vehicle's folder in the ArduPilot sources
    QSet<QString> _downloadingArduPilotNotes;  ///< Folders
};
