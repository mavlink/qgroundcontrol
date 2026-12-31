#include "AppSettings.h"

#include "AppMessages.h"
#include "FirmwarePluginManager.h"
#include "LinkManager.h"
#include "QGCFileHelper.h"
#include "QGCLoggingCategory.h"
#include "QGCMAVLink.h"
#include "QGCPalette.h"

#ifdef Q_OS_ANDROID
#include "AndroidInterface.h"
#endif

#include <ranges>

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QPointer>
#include <QtCore/QSettings>
#include <QtCore/QStandardPaths>

QGC_LOGGING_CATEGORY(AppSettingsLog, "Settings.AppSettings")

// Release languages are 90%+ complete
// clang-format off
QList<QLocale::Language> AppSettings::_rgReleaseLanguages = {
    QLocale::English,
    QLocale::Azerbaijani,
    QLocale::Chinese,
    QLocale::Japanese,
    QLocale::Korean,
    QLocale::Portuguese,
    QLocale::Russian,
};
// clang-format on

// Partial languages are 40%+ complete
QList<QLocale::Language> AppSettings::_rgPartialLanguages = {
    QLocale::Ukrainian,
};

// clang-format off
AppSettings::LanguageInfo_t AppSettings::_rgLanguageInfo[] = {
    { QLocale::AnyLanguage,     "System" },                     // Must be first
    { QLocale::Azerbaijani,     "Azerbaijani (Azerbaijani)" },
    { QLocale::Bulgarian,       "български (Bulgarian)" },
    { QLocale::Chinese,         "中文 (Chinese)" },
    { QLocale::Dutch,           "Nederlands (Dutch)" },
    { QLocale::English,         "English" },
    { QLocale::Finnish,         "Suomi (Finnish)" },
    { QLocale::French,          "Français (French)" },
    { QLocale::German,          "Deutsche (German)" },
    { QLocale::Greek,           "Ελληνικά (Greek)" },
    { QLocale::Hebrew,          "עברית (Hebrew)" },
    { QLocale::Italian,         "Italiano (Italian)" },
    { QLocale::Japanese,        "日本語 (Japanese)" },
    { QLocale::Korean,          "한국어 (Korean)" },
    { QLocale::NorwegianBokmal, "Norsk (Norwegian)" },
    { QLocale::Polish,          "Polskie (Polish)" },
    { QLocale::Portuguese,      "Português (Portuguese)" },
    { QLocale::Russian,         "Pусский (Russian)" },
    { QLocale::Spanish,         "Español (Spanish)" },
    { QLocale::Swedish,         "Svenska (Swedish)" },
    { QLocale::Turkish,         "Türk (Turkish)" }
};
// clang-format on

#ifdef Q_OS_ANDROID
static bool androidSaveRootUsable(const QString& rootPath)
{
    return !rootPath.isEmpty() && QDir(rootPath).exists() && QFileInfo(rootPath).isWritable();
}

static QString androidAppSpecificSaveRoot()
{
    // Not GenericDataLocation, which before Android 11 is the root of shared storage. The app's directory on shared
    // storage is listed after its internal one, and is the one a user can reach.
    const QStringList appDataPaths = QStandardPaths::standardLocations(QStandardPaths::AppDataLocation);
    for (const QString& appDataPath : appDataPaths | std::views::reverse) {
        if (androidSaveRootUsable(appDataPath)) {
            return appDataPath;
        }
    }

    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
}

void AppSettings::_updateAndroidSavePath()
{
    // Temporary storage for unattended runs needs no shared-storage permission UI.
    if (defaultSaveLocation == QStandardPaths::TempLocation) {
        const QDir tempDir(QStandardPaths::writableLocation(defaultSaveLocation));
        savePath()->setRawValue(tempDir.filePath(QCoreApplication::applicationName()));
        return;
    }

    QString rootPath;
    if (!androidDontSaveToSDCard()->rawValue().toBool()) {
        // Without the storage permission this returns empty and launches the system permission UI. The result
        // comes back through _onAndroidStoragePermission().
        rootPath = AndroidInterface::getSDCardPath();
        qCDebug(AppSettingsLog) << "AndroidInterface::getSDCardPath()" << rootPath;
        if (rootPath.isEmpty() || !QDir(rootPath).exists()) {
            rootPath.clear();
            qCWarning(AppSettingsLog) << "Save to SD card specified for application data. But no SD card present or "
                                         "permissions not granted. Using Documents folder.";
        } else if (!QFileInfo(rootPath).isWritable()) {
            rootPath.clear();
            if (QNativeInterface::QAndroidApplication::sdkVersion() < 30) {
                // Android 9 and 10 only let system apps write to the root of an SD card. Turning the setting off
                // keeps this from showing at every start.
                QGC::showAppMessage(
                    tr("This version of Android does not allow saving to the SD card. Application "
                       "data is saved in the Documents folder."));
                androidDontSaveToSDCard()->setRawValue(true);
            } else {
                QGC::showAppMessage(
                    tr("Save to SD card specified for application data. But SD card is write protected. Using Documents "
                       "folder."));
            }
        }
    }

    if (rootPath.isEmpty()) {
        rootPath = AndroidInterface::getDocumentsPath();
        qCDebug(AppSettingsLog) << "AndroidInterface::getDocumentsPath()" << rootPath;
        if (!androidSaveRootUsable(rootPath)) {
            rootPath = androidAppSpecificSaveRoot();
            qCWarning(AppSettingsLog) << "Documents folder is not writable. Using app-specific storage:" << rootPath;
        }
    }

    savePath()->setRawValue(QDir(rootPath).filePath(QCoreApplication::applicationName()));
}

void AppSettings::_onAndroidStoragePermission(bool granted)
{
    if (granted) {
        // Before Android 11 the grant also opens the shared Documents folder, whatever the SD card setting
        _updateAndroidSavePath();
    } else if (!androidDontSaveToSDCard()->rawValue().toBool()) {
        qCWarning(AppSettingsLog) << "Storage permission request denied; disabling save to SD card";
        androidDontSaveToSDCard()->setRawValue(true);
    }
}
#endif

DECLARE_SETTINGGROUP(App, "")
{
    // Don't offer firmware classes whose plugin factory is not registered in this build
    const QList<QGCMAVLink::FirmwareClass_t> supportedFirmwareClasses = FirmwarePluginManager::instance()->supportedFirmwareClasses();
    const auto isSupported = [&supportedFirmwareClasses](const QVariant& value) {
        return supportedFirmwareClasses.contains(static_cast<QGCMAVLink::FirmwareClass_t>(value.toUInt()));
    };
    for (const char* factName : {preferredFirmwareClassName, offlineEditingFirmwareClassName}) {
        FactMetaData* const metaData = _nameToMetaDataMap.value(factName);
        if (!metaData) {
            qCWarning(AppSettingsLog) << "Missing metadata for fact" << factName;
            continue;
        }
        const QVariantList enumValues = metaData->enumValues();
        for (const QVariant& enumValue : enumValues) {
            if (!isSupported(enumValue)) {
                metaData->removeEnumInfo(enumValue);
            }
        }
    }

    // A previously stored value (or even the default) may no longer be supported by this build
    for (Fact* const fact : {preferredFirmwareClass(), offlineEditingFirmwareClass()}) {
        if (!isSupported(fact->rawValue())) {
            if (isSupported(fact->rawDefaultValue())) {
                fact->setRawValue(fact->rawDefaultValue());
            } else if (!fact->enumValues().isEmpty()) {
                fact->setRawValue(fact->enumValues().constFirst());
            }
        }
    }

    QGCPalette::setGlobalTheme(indoorPalette()->rawValue().toBool() ? QGCPalette::Dark : QGCPalette::Light);

    // Instantiate savePath so we can check for override and setup default path if needed

    SettingsFact* savePathFact = qobject_cast<SettingsFact*>(savePath());
#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
    // Mobile builds always use the runtime generated location for savePath.
    bool userHasModifiedSavePath = false;
#else
    bool userHasModifiedSavePath = !savePathFact->rawValue().toString().isEmpty() || !_nameToMetaDataMap[savePathName]->rawDefaultValue().toString().isEmpty();
#endif

    if (!userHasModifiedSavePath) {
#if defined(Q_OS_ANDROID)
        AndroidInterface::setStoragePermissionHandler([settings = QPointer(this)](bool granted) {
            if (settings) {
                settings->_onAndroidStoragePermission(granted);
            }
        });
        _updateAndroidSavePath();
        savePathFact->setUserVisible(false);
#elif defined(Q_OS_IOS)
        // This will expose the directories directly to the File iOs app
        QDir rootDir = QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation));
        savePathFact->setRawValue(rootDir.absolutePath());
        savePathFact->setUserVisible(false);
#else
        const QDir rootDir(QStandardPaths::writableLocation(defaultSaveLocation));
        savePathFact->setRawValue(rootDir.filePath(QCoreApplication::applicationName()));
#endif
    }

    // Before savePathsChanged, whose listeners read the child directories
    connect(savePathFact, &Fact::rawValueChanged, this, &AppSettings::_checkSavePathDirectories);
    connect(savePathFact, &Fact::rawValueChanged, this, &AppSettings::savePathsChanged);

#ifdef Q_OS_ANDROID
    connect(androidDontSaveToSDCard(), &Fact::rawValueChanged, this, &AppSettings::_updateAndroidSavePath);
#endif

    _checkSavePathDirectories();

    // When a specific preferred firmware/vehicle is chosen, keep the offline editing settings in sync
    connect(preferredFirmwareClass(), &Fact::rawValueChanged, this, [this](QVariant value) {
        if (value.toUInt() != 0) {
            offlineEditingFirmwareClass()->setRawValue(value);
        }
    });
    connect(preferredVehicleClass(), &Fact::rawValueChanged, this, [this](QVariant value) {
        if (value.toUInt() != 0) {
            offlineEditingVehicleClass()->setRawValue(value);
        }
    });
}

DECLARE_SETTINGSFACT(AppSettings, preferredFirmwareClass)
DECLARE_SETTINGSFACT(AppSettings, preferredVehicleClass)
DECLARE_SETTINGSFACT(AppSettings, offlineEditingFirmwareClass)
DECLARE_SETTINGSFACT(AppSettings, offlineEditingVehicleClass)
DECLARE_SETTINGSFACT(AppSettings, offlineEditingCruiseSpeed)
DECLARE_SETTINGSFACT(AppSettings, offlineEditingHoverSpeed)
DECLARE_SETTINGSFACT(AppSettings, offlineEditingAscentSpeed)
DECLARE_SETTINGSFACT(AppSettings, offlineEditingDescentSpeed)
DECLARE_SETTINGSFACT(AppSettings, batteryPercentRemainingAnnounce)
DECLARE_SETTINGSFACT(AppSettings, defaultMissionItemAltitude)
DECLARE_SETTINGSFACT(AppSettings, audioMuted)
DECLARE_SETTINGSFACT(AppSettings, audioVolume)
DECLARE_SETTINGSFACT(AppSettings, virtualJoystick)
DECLARE_SETTINGSFACT(AppSettings, virtualJoystickAutoCenterThrottle)
DECLARE_SETTINGSFACT(AppSettings, virtualJoystickLeftHandedMode)
DECLARE_SETTINGSFACT(AppSettings, uiScalePercent)
DECLARE_SETTINGSFACT(AppSettings, savePath)
DECLARE_SETTINGSFACT(AppSettings, androidDontSaveToSDCard)
DECLARE_SETTINGSFACT(AppSettings, androidUsePosixSerial)
DECLARE_SETTINGSFACT(AppSettings, useChecklist)
DECLARE_SETTINGSFACT(AppSettings, enforceChecklist)
DECLARE_SETTINGSFACT(AppSettings, enableMultiVehiclePanel)
DECLARE_SETTINGSFACT(AppSettings, tiandituToken)
DECLARE_SETTINGSFACT(AppSettings, mapboxToken)
DECLARE_SETTINGSFACT(AppSettings, mapboxAccount)
DECLARE_SETTINGSFACT(AppSettings, mapboxStyle)
DECLARE_SETTINGSFACT(AppSettings, esriToken)
DECLARE_SETTINGSFACT(AppSettings, customURL)
DECLARE_SETTINGSFACT(AppSettings, vworldToken)
DECLARE_SETTINGSFACT(AppSettings, openaipToken)
DECLARE_SETTINGSFACT(AppSettings, gstDebugLevel)
DECLARE_SETTINGSFACT(AppSettings, followTarget)
DECLARE_SETTINGSFACT(AppSettings, clearSettingsNextBoot)
DECLARE_SETTINGSFACT(AppSettings, disableAllPersistence)
DECLARE_SETTINGSFACT(AppSettings, firstRunPromptIdsShown)
DECLARE_SETTINGSFACT(AppSettings, lastNotifiedStableVersion)
DECLARE_SETTINGSFACT(AppSettings, favoriteParameters)
DECLARE_SETTINGSFACT(AppSettings, showAppLogTimestampAsElapsedTime)

DECLARE_SETTINGSFACT_NO_FUNC(AppSettings, indoorPalette)
{
    if (!_indoorPaletteFact) {
        _indoorPaletteFact = _createSettingsFact(indoorPaletteName);
        connect(_indoorPaletteFact, &Fact::rawValueChanged, this, &AppSettings::_indoorPaletteChanged);
    }
    return _indoorPaletteFact;
}

DECLARE_SETTINGSFACT_NO_FUNC(AppSettings, qLocaleLanguage)
{
    if (!_qLocaleLanguageFact) {
        _qLocaleLanguageFact = _createSettingsFact(qLocaleLanguageName);
        connect(_qLocaleLanguageFact, &Fact::rawValueChanged, this, &AppSettings::languageSettingChanged);

        FactMetaData* metaData = _qLocaleLanguageFact->metaData();
        QStringList rgEnumStrings;
        QVariantList rgEnumValues;

        // System is always an available selection
        rgEnumStrings.append(_rgLanguageInfo[0].languageName);
        rgEnumValues.append(_rgLanguageInfo[0].languageId);

        for (const auto& languageInfo : _rgLanguageInfo) {
            if (_rgReleaseLanguages.contains(languageInfo.languageId)) {
                rgEnumStrings.append(languageInfo.languageName);
                rgEnumValues.append(languageInfo.languageId);
            }
        }
        for (const auto& languageInfo : _rgLanguageInfo) {
            if (_rgPartialLanguages.contains(languageInfo.languageId)) {
                rgEnumStrings.append(QString(languageInfo.languageName) + AppSettings::tr(" (Partial)"));
                rgEnumValues.append(languageInfo.languageId);
            }
        }
#ifdef QGC_DAILY_BUILD
        // Only daily builds include full set of languages for testing purposes
        for (const auto& languageInfo : _rgLanguageInfo) {
            if (!_rgReleaseLanguages.contains(languageInfo.languageId) && !_rgPartialLanguages.contains(languageInfo.languageId)) {
                rgEnumStrings.append(QString(languageInfo.languageName) + AppSettings::tr(" (Test Only)"));
                rgEnumValues.append(languageInfo.languageId);
            }
        }
#endif
#ifdef QT_DEBUG
        // Debug builds include pseudo-localization for UI layout testing
        rgEnumStrings.append(AppSettings::tr("Pseudo Localization (Test Only)"));
        rgEnumValues.append(QLocale::Esperanto);
#endif
        metaData->setEnumInfo(rgEnumStrings, rgEnumValues);

        if (_qLocaleLanguageFact->enumIndex() == -1) {
            _qLocaleLanguageFact->setRawValue(QLocale::AnyLanguage);
        }
    }
    return _qLocaleLanguageFact;
}

void AppSettings::_checkSavePathDirectories(void)
{
    const QString savePath = this->savePath()->rawValue().toString();
    if (QGCFileHelper::ensureDirectoryExists(savePath)) {
        // Create all subdirectories
        QGCFileHelper::ensureDirectoryExists(QGCFileHelper::joinPath(savePath, parameterDirectory));
        QGCFileHelper::ensureDirectoryExists(QGCFileHelper::joinPath(savePath, telemetryDirectory));
        QGCFileHelper::ensureDirectoryExists(QGCFileHelper::joinPath(savePath, missionDirectory));
        QGCFileHelper::ensureDirectoryExists(QGCFileHelper::joinPath(savePath, logDirectory));
        QGCFileHelper::ensureDirectoryExists(QGCFileHelper::joinPath(savePath, videoDirectory));
        QGCFileHelper::ensureDirectoryExists(QGCFileHelper::joinPath(savePath, photoDirectory));
        QGCFileHelper::ensureDirectoryExists(QGCFileHelper::joinPath(savePath, crashDirectory));
        QGCFileHelper::ensureDirectoryExists(QGCFileHelper::joinPath(savePath, mavlinkActionsDirectory));
        QGCFileHelper::ensureDirectoryExists(QGCFileHelper::joinPath(savePath, settingsDirectory));
    }
}

QString AppSettings::_childSavePath(const char* directory)
{
    const QString rootPath = savePath()->rawValue().toString();
    if (rootPath.isEmpty()) {
        return QString();
    }

    const QDir rootDir(rootPath);
    if (!rootDir.exists()) {
        return QString();
    }

    return rootDir.filePath(directory);
}

void AppSettings::_indoorPaletteChanged(void)
{
    QGCPalette::setGlobalTheme(indoorPalette()->rawValue().toBool() ? QGCPalette::Dark : QGCPalette::Light);
}

QString AppSettings::missionSavePath(void)
{
    return _childSavePath(missionDirectory);
}

QString AppSettings::parameterSavePath(void)
{
    return _childSavePath(parameterDirectory);
}

QString AppSettings::telemetrySavePath(void)
{
    return _childSavePath(telemetryDirectory);
}

QString AppSettings::logSavePath(void)
{
    return _childSavePath(logDirectory);
}

QString AppSettings::videoSavePath(void)
{
    return _childSavePath(videoDirectory);
}

QString AppSettings::photoSavePath(void)
{
    return _childSavePath(photoDirectory);
}

QString AppSettings::crashSavePath(void)
{
    return _childSavePath(crashDirectory);
}

QString AppSettings::mavlinkActionsSavePath(void)
{
    return _childSavePath(mavlinkActionsDirectory);
}

QString AppSettings::settingsSavePath(void)
{
    return _childSavePath(settingsDirectory);
}

QList<int> AppSettings::firstRunPromptsIdsVariantToList(const QVariant& firstRunPromptIds)
{
    QList<int> rgIds;

    QStringList strIdList = firstRunPromptIds.toString().split(",", Qt::SkipEmptyParts);

    for (const QString& strId : strIdList) {
        rgIds.append(strId.toInt());
    }
    return rgIds;
}

QVariant AppSettings::firstRunPromptsIdsListToVariant(const QList<int>& rgIds)
{
    QStringList strList;
    for (int id : rgIds) {
        strList.append(QString::number(id));
    }
    return QVariant(strList.join(","));
}

void AppSettings::firstRunPromptIdsMarkIdAsShown(int id)
{
    QList<int> rgIds = firstRunPromptsIdsVariantToList(firstRunPromptIdsShown()->rawValue());
    if (!rgIds.contains(id)) {
        rgIds.append(id);
        firstRunPromptIdsShown()->setRawValue(firstRunPromptsIdsListToVariant(rgIds));
    }
}

/// Returns the current qLocaleLanguage setting bypassing the standard SettingsGroup path. It also validates
/// that the value is a supported language. This should only be used by QGCApplication::setLanguage to query
/// the language setting as early in the boot process as possible. Specfically prior to any JSON files being
/// loaded such that JSON file can be translated. Also since this is a one-off mechanism custom build overrides
/// for language are not currently supported.
QLocale::Language AppSettings::_qLocaleLanguageEarlyAccess(void)
{
    QSettings settings;

    // Note that the AppSettings group has no group name
    QLocale::Language localeLanguage = static_cast<QLocale::Language>(settings.value(qLocaleLanguageName).toInt());
    for (auto& languageInfo : _rgLanguageInfo) {
        if (languageInfo.languageId == localeLanguage) {
            return localeLanguage;
        }
    }

#ifdef QT_DEBUG
    if (localeLanguage == QLocale::Esperanto) {
        return localeLanguage;
    }
#endif

    localeLanguage = QLocale::AnyLanguage;
    settings.setValue(qLocaleLanguageName, localeLanguage);

    return localeLanguage;
}
