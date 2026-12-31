#include "QGCApplication.h"

#include <QtCore/QEvent>
#include <QtCore/QFile>
#include <QtCore/QLibraryInfo>
#include <QtCore/QMetaMethod>
#include <QtCore/QMetaObject>
#include <QtCore/QStandardPaths>
#include <QtCore/QThread>
#include <QtCore/private/qthread_p.h>
#include <QtGui/QFontDatabase>
#include <QtGui/QIcon>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlContext>
#include <QtQuick/QQuickImageProvider>
#include <QtQuick/QQuickWindow>
#include <QtQuickControls2/QQuickStyle>
#include <QtSvg/QSvgRenderer>

#include "ADSBVehicleManager.h"
#include "ADSBVehicleManagerSettings.h"
#include "APMAutoPilotPlugin.h"
#include "APMFirmwarePlugin.h"
#include "APMMavlinkStreamRateSettings.h"
#include "AppMessages.h"
#include "AppSettings.h"
#include "AudioOutput.h"
#include "BetaflightAutoPilotPlugin.h"
#include "CameraVideo.h"
#include "ColoredSvgImageProvider.h"
#include "CompressedSignals.h"
#include "Fact.h"
#include "FactValueGrid.h"
#include "FirmwarePlugin.h"
#include "FirmwarePluginManager.h"
#include "FollowMe.h"
#include "GPSManager.h"
#include "GPSVehicleBindings.h"
#include "GenericAutoPilotPlugin.h"
#include "GeometryImage.h"
#include "GimbalController.h"
#include "GraphicsSetup.h"
#include "Joystick.h"
#include "JoystickManager.h"
#include "JsonParsing.h"
#include "LinkManager.h"
#include "LogManager.h"
#include "LogManagerSettings.h"
#include "LogModel.h"
#include "MAVLinkMessageInfo.h"
#include "MAVLinkProtocol.h"
#include "MAVLinkSigningKeys.h"
#include "MavlinkSettings.h"
#include "MissionCommandTree.h"
#include "MissionManager.h"
#include "MissionPlanningDefaults.h"
#include "MonotonicClock.h"
#include "MultiVehicleManager.h"
#include "NTRIPManager.h"
#include "NTRIPVehicleGgaSource.h"
#include "PX4AutoPilotPlugin.h"
#include "ParameterManager.h"
#include "PlanMasterController.h"
#include "PositionManager.h"
#include "QGCCameraManager.h"
#include "QGCCommandLineParser.h"
#include "QGCCorePlugin.h"
#include "QGCFormat.h"
#include "QGCImageProvider.h"
#include "QGCLoggingCategory.h"
#include "QGCLoggingCategoryManager.h"
#include "QGCMapEngine.h"
#include "QGCNetworkHelper.h"
#include "QGCPalette.h"
#include "QGCVersionCheck.h"
#include "QGroundControlQmlGlobal.h"
#include "QmlObjectListModel.h"
#include "ScreenToolsController.h"
#include "SettingsGroup.h"
#include "SettingsManager.h"
#include "TerrainDataMonitor.h"
#include "UnitsSettings.h"
#include "Vehicle.h"
#include "VehicleCameraControl.h"
#include "VehiclePlanBindings.h"
#include "VehicleServices.h"
#include "VideoBackend.h"
#include "VideoManager.h"
#include "VideoSettings.h"
#include "qgc_version.h"

#ifdef QGC_CUSTOM_BUILD
#include CUSTOMHEADER
#endif

#if defined(Q_OS_ANDROID)
#include "AndroidInterface.h"
#elif defined(Q_OS_IOS)
#include "MobileScreenMgr.h"
#else
#include "SignalHandler.h"
#endif

#ifndef QGC_NO_SERIAL_LINK
#include "FirmwareUpgradeServices.h"
#include "SerialLink.h"
#ifdef Q_OS_ANDROID
#include "AndroidSerialApp.h"
#endif
#endif

QGC_LOGGING_CATEGORY(QGCApplicationLog, "API.QGCApplication")
QGC_LOGGING_CATEGORY(QGCAppMessageLog, "API.QGCApplication.AppMessage")

namespace {

template <typename Plugin>
AutoPilotPlugin* createAutoPilotPlugin(Vehicle* vehicle)
{
    return vehicle ? new Plugin(vehicle, vehicle) : nullptr;
}

bool writeGuidedMissionItem(Vehicle* vehicle, const QGeoCoordinate& coordinate)
{
    MissionManager* const manager = vehicle ? vehicle->missionManager() : nullptr;
    if (!manager) {
        return false;
    }
    manager->writeArduPilotGuidedMissionItem(coordinate, false /* altChangeOnly */);
    return true;
}

// A test run has its own application name, which desktop platforms put in the path of the settings and cache
// locations. Android and iOS do not: there these are the installed application's own directories, as the save path
// is on iOS, the application's Documents.
bool isTestRunDirectory(const QDir& dir)
{
    return dir.absolutePath().split(QLatin1Char('/')).contains(QCoreApplication::applicationName());
}

}  // namespace

QGCApplication::QGCApplication(int& argc, char* argv[], const QGCCommandLineParser::CommandLineParseResult& cli)
    : QGuiApplication(argc, argv)
    , _simpleBootTest(cli.simpleBootTest)
    , _unitTestRun(cli.runningUnitTests)
    , _logOutput(cli.logOutput)
    , _systemId(cli.systemId.value_or(0))
{
    _instance = this;
    CameraVideo::setProvider([] { return VideoManager::instance()->cameraVideo(); });
    Vehicle::setApplicationServices({
        .bindPlans = VehiclePlanBindings::bind,
        .sendPlan = PlanMasterController::sendPlanToVehicle,
        .createGimbalController = [](Vehicle* vehicle) { return new GimbalController(vehicle); },
        .gimbalControllerObject = [](GimbalController* controller) -> QObject* { return controller; },
        .cameraManagerObject = [](QGCCameraManager* manager) -> QObject* { return manager; },
        .cameraList = [](const QGCCameraManager* manager) -> const QVariantList& { return manager->cameraList(); },
        .stopCameraTracking = [](QGCCameraManager* manager) { manager->stopTracking(); },
        .activeJoystickEnabled = [] { return JoystickManager::instance()->activeJoystickEnabledForActiveVehicle(); },
        .receiveADSB = [](const mavlink_message_t& message) { ADSBVehicleManager::instance()->mavlinkMessageReceived(message); },
    });
    FirmwarePlugin::setApplicationServices({
        .createGenericAutoPilot = createAutoPilotPlugin<GenericAutoPilotPlugin>,
        .createAPMAutoPilot = createAutoPilotPlugin<APMAutoPilotPlugin>,
        .createBetaflightAutoPilot = createAutoPilotPlugin<BetaflightAutoPilotPlugin>,
        .createPX4AutoPilot = createAutoPilotPlugin<PX4AutoPilotPlugin>,
        .createCameraManager = [](Vehicle* vehicle) { return new QGCCameraManager(vehicle); },
        .createCameraControl = [](const mavlink_camera_information_t* info, Vehicle* vehicle, int compID, QObject* parent) -> MavlinkCameraControlInterface* {
            return new VehicleCameraControl(info, vehicle, compID, parent);
        },
        .writeGuidedMissionItem = writeGuidedMissionItem,
        .setMotorInterlock = APMFirmwarePlugin::sendMotorInterlock,
    });
#ifndef QGC_NO_SERIAL_LINK
    FirmwareUpgradeServices::setProvider({
        .firmwareClassSupported = [](QGCMAVLink::FirmwareClass_t firmwareClass) { return FirmwarePluginManager::instance()->firmwareClassSupported(firmwareClass); },
        .cacheParameterMetaDataFile =
            [](MAV_AUTOPILOT firmwareType, const QString& filename) {
                if (FirmwarePlugin* const plugin = FirmwarePluginManager::instance()->firmwarePluginForAutopilot(firmwareType, MAV_TYPE_GENERIC)) {
                    plugin->cacheParameterMetaDataFile(filename);
                }
            },
    });
#endif
    Joystick::setGimbalBinding(GimbalController::setJoystickEnabled);
    MAVLinkMessageInfo::setCommandLabelProvider([](uint16_t command) { return MissionCommandTree::instance()->commandLabels(static_cast<MAV_CMD>(command)); });
    QGCCorePlugin::setApplicationServices({
#ifdef QGC_CUSTOM_BUILD
        .customInstance = []() -> QGCCorePlugin* { return CUSTOMCLASS::instance(); },
#endif
        .showVehiclePreferences = [] { return !FirmwarePluginManager::instance()->singleVehicleSupport(); },
        .joystickManager = []() -> QObject* { return JoystickManager::instance(); },
        .createGridDefaults = [](FactValueGrid* grid) { grid->createDefaultSettings(); },
        .createVideoReceiver = [](QObject* parent) { return VideoBackend::instance().createReceiver(parent); },
        .complexMissionItemNames = MissionPlanningDefaults::complexMissionItemNames,
        .planCreators = MissionPlanningDefaults::planCreators,
        .createComplexMissionItem = MissionPlanningDefaults::createComplexMissionItem,
    });
    QGroundControlQmlGlobal::setApplicationServices({
        .missionCommandTree = MissionCommandTree::instance,
        .videoManager = VideoManager::instance,
        .newStableVersion = [] { return QGCVersionCheck::instance()->newStableVersion(); },
        .connectVersionCheck =
            [](QGroundControlQmlGlobal* global) {
                (void) QObject::connect(QGCVersionCheck::instance(), &QGCVersionCheck::newStableVersionChanged, global, &QGroundControlQmlGlobal::newStableVersionChanged);
            },
    });
    SettingsGroup::setVisibilityProvider([](const QString& name) { return QGCCorePlugin::instance()->overrideSettingsGroupVisibility(name); });
    FactMetaData::setSettingsProvider({
        .adjustMetaData =
            [](const QString& group, FactMetaData& metaData, bool& visible) {
                SettingsManager::adjustSettingMetaData(group, metaData, visible);
                QGCCorePlugin::instance()->adjustSettingMetaData(group, metaData, visible);
            },
        .unitTranslation =
            [](const QString& rawUnits) {
                const auto* const settings = SettingsManager::instance();
                auto* const units = settings ? settings->unitsSettings() : nullptr;
                return units ? units->unitTranslation(rawUnits) : FactMetaData::UnitTranslation{};
            },
    });
    QGC::setAppMessageHandler({
        .appMessage = [this](const QString& message, const QString& title) { showAppMessage(message, title); },
        .criticalVehicleMessage = [this](const QString& message) { showCriticalVehicleMessage(message); },
        .rebootAppMessage = [this](const QString& message, const QString& title) { showRebootAppMessage(message, title); },
        .missingParameter = [this](int componentId, const QString& name) { _reportMissingParameter(componentId, name); },
    });
    (void) MonotonicClock::uptimeMs();  // starts counting
    ScreenToolsController::setFakeMobile(cli.fakeMobile);

    // Setup for network proxy support
    QGCNetworkHelper::initializeProxySupport();

    bool fClearSettingsOptions = cli.clearSettingsOptions;  // Clear stored settings
    const bool fClearCache = cli.clearCache;                // Clear parameter/airframe caches
    const QString loggingOptions = cli.loggingOptions.value_or(QString(""));

    // Set up timer for delayed missing fact display
    _missingParamsDelayedDisplayTimer.setSingleShot(true);
    _missingParamsDelayedDisplayTimer.setInterval(_missingParamsDelayedDisplayTimerTimeout);
    (void) connect(&_missingParamsDelayedDisplayTimer, &QTimer::timeout, this, &QGCApplication::_missingParamsDisplay);

    const bool testRun = _unitTestRun || _simpleBootTest;
    if (testRun) {
        AppSettings::defaultSaveLocation = QStandardPaths::TempLocation;
    }

    // Set application information
    QString applicationName;
    if (testRun) {
        applicationName = testRunName(cli.unitTests.value(0));
    } else {
#ifdef QGC_DAILY_BUILD
        // This gives daily builds their own separate settings space. Allowing you to use daily and stable builds
        // side by side without daily screwing up your stable settings.
        applicationName = QStringLiteral("%1 Daily").arg(QGC_APP_NAME);
#else
        applicationName = QGC_APP_NAME;
#endif
    }
    setApplicationName(applicationName);
    setDesktopFileName(QGC_PACKAGE_NAME);
    setOrganizationName(QGC_ORG_NAME);
    setOrganizationDomain(QGC_ORG_DOMAIN);
    setApplicationVersion(QString(QGC_APP_VERSION_STR));

    // Set settings format
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings settings;
    qCDebug(QGCApplicationLog) << "Settings location" << settings.fileName() << "Is writable?:" << settings.isWritable();

    if (!settings.isWritable()) {
        qCWarning(QGCApplicationLog) << "Settings location is not writable";
    }

    // The setting will delete all settings on this boot
    fClearSettingsOptions |= settings.value(AppSettings::clearSettingsNextBootKey, false).toBool();

    if (testRun) {
        // Unit tests run with clean settings
        fClearSettingsOptions = true;
    }

    if (fClearSettingsOptions) {
        // User requested settings to be cleared on command line
        settings.clear();

        // Clear parameter cache
        QDir paramDir(ParameterManager::parameterCacheDir());
        if (!testRun || isTestRunDirectory(paramDir)) {
            paramDir.removeRecursively();
            paramDir.mkpath(paramDir.absolutePath());
        }
    } else {
        // Determine if upgrade message for settings version bump is required. Check and clear must happen before
        // toolbox is started since that will write some settings.
        if (settings.contains(_settingsVersionKey)) {
            if (settings.value(_settingsVersionKey).toInt() != QGC_SETTINGS_VERSION) {
                settings.clear();
                _settingsUpgraded = true;
            }
        }
    }
    settings.setValue(_settingsVersionKey, QGC_SETTINGS_VERSION);

    if (fClearCache) {
        QDir dir(ParameterManager::parameterCacheDir());
        dir.removeRecursively();
        QFile parameter(ParameterManager::cachedParameterMetaDataFile());
        parameter.remove();
        QFile airframe(ParameterManager::cachedAirframeMetaDataFile());
        airframe.remove();

        // Clear versioned parameter metadata cache
        const QString metaDataCachePath = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/ParameterMetaData");
        QDir(metaDataCachePath).removeRecursively();
    }

    // Set up our logging filters
    QGCLoggingCategoryManager::init();
    QGCLoggingCategoryManager::instance()->installFilter(loggingOptions);

    // We need to set language as early as possible prior to loading on JSON files.
    setLanguage();

    // Force old SVG Tiny 1.2 behavior for compatibility
    QSvgRenderer::setDefaultOptions(QtSvg::Tiny12FeaturesOnly);
}

void QGCApplication::setLanguage()
{
    _locale = QLocale::system();
    qCDebug(QGCApplicationLog) << "System reported locale:" << _locale << "; Name" << _locale.name()
                               << "; Preferred (used in maps): " << (QLocale::system().uiLanguages().length() > 0 ? QLocale::system().uiLanguages()[0] : "None");

    QLocale::Language possibleLocale = AppSettings::_qLocaleLanguageEarlyAccess();
    if (possibleLocale != QLocale::AnyLanguage) {
        _locale = QLocale(possibleLocale);
    }
    //-- We have specific fonts for Korean
    if (_locale == QLocale::Korean) {
        qCDebug(QGCApplicationLog) << "Loading Korean fonts" << _locale.name();
        if (QFontDatabase::addApplicationFont(":/fonts/NanumGothic-Regular") < 0) {
            qCWarning(QGCApplicationLog) << "Could not load /fonts/NanumGothic-Regular font";
        }
        if (QFontDatabase::addApplicationFont(":/fonts/NanumGothic-Bold") < 0) {
            qCWarning(QGCApplicationLog) << "Could not load /fonts/NanumGothic-Bold font";
        }
    }

    // Use English plurals for the C locale without changing its number formatting.
    const QLocale translationLocale = _locale.language() == QLocale::C ? QLocale(QLocale::English) : _locale;
    const QString translationName = translationLocale.name();
    const bool loadQtAndJson = translationName != "en_US";
    qCDebug(QGCApplicationLog) << "Loading localizations for" << translationName;
    removeTranslator(JsonParsing::translator());
    removeTranslator(&_qgcTranslatorSourceCode);
    removeTranslator(&_qgcTranslatorQtLibs);
    if (_locale.name() != "en_US") {
        QLocale::setDefault(_locale);
    }
    if (loadQtAndJson) {
        if (_qgcTranslatorQtLibs.load("qt_" + translationName, QLibraryInfo::path(QLibraryInfo::TranslationsPath))) {
            installTranslator(&_qgcTranslatorQtLibs);
        } else {
            qCWarning(QGCApplicationLog) << "Qt lib localization for" << translationName << "is not present";
        }
    }

    if (_qgcTranslatorSourceCode.load(translationLocale, QLatin1String("qgc_source_"), "", ":/i18n")) {
        installTranslator(&_qgcTranslatorSourceCode);
    } else {
        qCWarning(QGCApplicationLog) << "Error loading source localization for" << translationName;
    }

    if (loadQtAndJson) {
        if (JsonParsing::translator()->load(translationLocale, QLatin1String("qgc_json_"), "", ":/i18n")) {
            installTranslator(JsonParsing::translator());
        } else {
            qCWarning(QGCApplicationLog) << "Error loading json localization for" << translationName;
        }
    }

    if (_qmlAppEngine) {
        _qmlAppEngine->retranslate();
    }

    QGC::setApplicationLocale(_locale);
    emit languageChanged(_locale);
}

QGCApplication::~QGCApplication()
{
    SettingsGroup::setVisibilityProvider(nullptr);
    FactMetaData::setSettingsProvider({});
    QGroundControlQmlGlobal::setApplicationServices({});
    QGCCorePlugin::setApplicationServices({});
    MAVLinkMessageInfo::setCommandLabelProvider(nullptr);
    Joystick::setGimbalBinding(nullptr);
#ifndef QGC_NO_SERIAL_LINK
    FirmwareUpgradeServices::setProvider({});
#endif
    FirmwarePlugin::setApplicationServices({});
    Vehicle::setApplicationServices({});
    CameraVideo::setProvider(nullptr);
    QGC::clearAppMessageHandler();
    _instance = nullptr;
}

void QGCApplication::_initSettings()
{
    SettingsManager* const settings = SettingsManager::instance();
    settings->init(FirmwarePluginManager::instance()->supportedFirmwareClasses(), VideoManager::settingsOptions());

    Fact* const indoorPalette = settings->appSettings()->indoorPalette();
    const auto applyTheme = [indoorPalette]() { QGCPalette::setGlobalTheme(indoorPalette->rawValue().toBool() ? QGCPalette::Dark : QGCPalette::Light); };
    applyTheme();
    (void) connect(indoorPalette, &Fact::rawValueChanged, this, applyTheme);

    (void) connect(settings->apmMavlinkStreamRateSettings(), &APMMavlinkStreamRateSettings::streamRateChanged, this, [](MAV_DATA_STREAM stream, uint16_t rate) {
        Vehicle* const vehicle = MultiVehicleManager::instance()->activeVehicle();
        if (vehicle) {
            vehicle->requestDataStream(stream, rate);
        }
    });
    QGCCorePlugin::instance()->registerCustomSettings(settings);
    (void) connect(settings->appSettings(), &AppSettings::languageSettingChanged, this, &QGCApplication::setLanguage);
    if (_systemId > 0) {
        qCDebug(QGCApplicationLog) << "Setting MAVLink System ID to:" << _systemId;
        settings->mavlinkSettings()->gcsMavlinkSystemID()->setRawValue(_systemId);
    }
}

void QGCApplication::init()
{
    _initSettings();
    LinkManager::instance()->setVehicleServices({
        .signingKeys = []() -> SigningKeyStore& { return *MAVLinkSigningKeys::instance(); },
        .hasActiveVehicle = []() { return MultiVehicleManager::instance()->activeVehicle() != nullptr; },
        .hasVehicles = []() { return !MultiVehicleManager::instance()->vehicles()->isEmpty(); },
    });
    _initLogging();
    _initADSB();
    GPSVehicleBindings::bindCorrections(GPSManager::instance()->corrections());
    (void) connect(FollowMe::instance(), &FollowMe::motionReportReady, this, [](Vehicle* vehicle, const FollowMe::GCSMotionReport& report, uint8_t capabilities) {
        if (vehicle) {
            vehicle->firmwarePlugin()->sendGCSMotionReport(vehicle, report, capabilities);
        }
    });

#if !defined(Q_OS_ANDROID) && !defined(Q_OS_IOS)
    if (const SignalHandler* const signalHandler = SignalHandler::current()) {
        (void) connect(signalHandler, &SignalHandler::terminateRequested, this, &QGCApplication::_closeWithoutConfirmation);
    }
#endif

    // Although this should really be in _initForNormalAppBoot putting it here allowws us to create unit tests which pop
    // up more easily
    if (QFontDatabase::addApplicationFont(":/fonts/opensans") < 0) {
        qCWarning(QGCApplicationLog) << "Could not load /fonts/opensans font";
    }

    if (QFontDatabase::addApplicationFont(":/fonts/opensans-demibold") < 0) {
        qCWarning(QGCApplicationLog) << "Could not load /fonts/opensans-demibold font";
    }

    if (_simpleBootTest) {
        // Since GStreamer builds are so problematic, the simple boot test initializes video and proves that the
        // packaged runtime decodes and records.
        const bool videoInitialized = _initVideo() && VideoBackend::instance().selfTest();
        const bool qmlRootLoaded = _initQmlRootWindow();
        _bootTestPassed = videoInitialized && qmlRootLoaded;
#if defined(Q_OS_ANDROID) && !defined(QGC_NO_SERIAL_LINK)
        // Java and C++ are bound to each other only as the app runs, so the boot test also proves that binding.
        _bootTestPassed = AndroidSerial::selfTest() && _bootTestPassed;
#endif
    } else if (!_unitTestRun) {
        _initForNormalAppBoot();
    }
}

void QGCApplication::_initLogging()
{
    LogManager* const logManager = LogManager::instance();
    AppSettings* const appSettings = SettingsManager::instance()->appSettings();
    LogManagerSettings* const logSettings = SettingsManager::instance()->logManagerSettings();

    const auto setDirectory = [logManager, appSettings]() { logManager->setLogDirectory(appSettings->logSavePath()); };
    setDirectory();
    (void) connect(appSettings, &AppSettings::savePathsChanged, logManager, setDirectory);

    const auto follow = [logManager](Fact* fact, auto apply) {
        apply(fact->rawValue());
        (void) connect(fact, &Fact::rawValueChanged, logManager, apply);
    };
    follow(logSettings->diskLoggingEnabled(), [logManager](const QVariant& value) { logManager->setDiskLoggingEnabled(value.toBool()); });
    follow(logSettings->diskLoggingMaxFileSizeMB(), [logManager](const QVariant& value) { logManager->setMaxLogFileSizeMB(value.toInt()); });
    follow(logSettings->diskLoggingMaxBackupFiles(), [logManager](const QVariant& value) { logManager->setMaxBackupFiles(value.toInt()); });
    follow(appSettings->showAppLogTimestampAsElapsedTime(), [logManager](const QVariant& value) { logManager->model()->setTimestampsElapsed(value.toBool()); });

    logManager->init();
}

void QGCApplication::_initADSB()
{
    ADSBVehicleManager* const adsb = ADSBVehicleManager::instance();
    ADSBVehicleManagerSettings* const settings = SettingsManager::instance()->adsbVehicleManagerSettings();

    const auto setEnabled = [adsb, settings](const QVariant& enabled) {
        if (enabled.toBool()) {
            adsb->startServerLink(settings->adsbServerHostAddress()->rawValue().toString(), settings->adsbServerPort()->rawValue().toUInt());
        } else {
            adsb->stopServerLink();
        }
    };
    setEnabled(settings->adsbServerConnectEnabled()->rawValue());
    (void) connect(settings->adsbServerConnectEnabled(), &Fact::rawValueChanged, adsb, setEnabled);
}

bool QGCApplication::_initVideo()
{
    QGCCorePlugin::instance();  // CorePlugin must be initialized before VideoManager for Video Cleanup
    VideoManager* videoManager = VideoManager::instance();
    videoManager->startVideoBackendInit();
    const bool initSucceeded = !_simpleBootTest || videoManager->waitForVideoBackendReady();
    _videoManagerInitialized = true;
    return initSucceeded;
}

void QGCApplication::registerImageProviders(QQmlApplicationEngine& engine) const
{
    engine.addImageProvider(_qgcImageProviderId, new QGCImageProvider());
    engine.addImageProvider(QLatin1String(ColoredSvgImageProvider::ProviderId), new ColoredSvgImageProvider());

    auto* const geometry = GeometryImage::VehicleGeometryImageProvider::instance();
    auto* const palette = new QGCPalette(geometry);
    const auto updateColors = [geometry, palette]() { geometry->setPalette(palette->textPrimary(), QGCPalette::globalTheme() == QGCPalette::Light); };
    updateColors();
    (void) connect(palette, &QGCPalette::paletteChanged, geometry, updateColors);
    engine.addImageProvider(QLatin1String(GeometryImage::VehicleGeometryImageProvider::ProviderId), geometry);
}

bool QGCApplication::_initQmlRootWindow()
{
    QQuickStyle::setStyle("Basic");
    QGCCorePlugin::instance()->init();
#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
    (void) connect(MultiVehicleManager::instance()->vehicles(), &QmlObjectListModel::countChanged, this, [active = false](int count) mutable {
        if (active == (count > 0)) {
            return;
        }
        active = count > 0;
#ifdef Q_OS_ANDROID
        AndroidInterface::setKeepScreenOn(active);
        AndroidInterface::setBackgroundWork(AndroidInterface::BackgroundWork::VehicleLink, active);
#else
        MobileScreenMgr::setKeepScreenOn(active);
#endif
    });
#endif
    MultiVehicleManager::instance()->init();
    (void) connect(MultiVehicleManager::instance(), &MultiVehicleManager::vehicleAdded, this, &QGCApplication::_provideImages);
    _qmlAppEngine = QGCCorePlugin::instance()->createQmlApplicationEngine(this);
    QObject::connect(_qmlAppEngine, &QQmlApplicationEngine::objectCreationFailed, this, QCoreApplication::quit, Qt::QueuedConnection);

    // Must register before createRootWindow — root QML references QGCColoredImage which resolves image://coloredsvg/...
    // at load time.
    registerImageProviders(*_qmlAppEngine);

    // RHI graphics config / forced device must be applied before the root window's scene graph initializes. Android
    // exposes the window synchronously when the root QML shows it, so configure it as soon as its surface exists.
    GraphicsSetup::configureMainWindowOnCreation();
    QGCCorePlugin::instance()->createRootWindow(_qmlAppEngine);

    return mainRootWindow() != nullptr;
}

void QGCApplication::_initAudio()
{
    AudioOutput* const audio = AudioOutput::instance();
    Fact* const volume = SettingsManager::instance()->appSettings()->audioVolume();
    Fact* const muted = SettingsManager::instance()->appSettings()->audioMuted();

    audio->init(volume->rawValue().toDouble(), muted->rawValue().toBool());
    (void) connect(volume, &Fact::valueChanged, audio, [audio, volume]() { audio->setVolume(volume->rawValue().toDouble()); });
    (void) connect(muted, &Fact::valueChanged, audio, [audio, muted]() { audio->setMuted(muted->rawValue().toBool()); });
}

void QGCApplication::_initForNormalAppBoot()
{
    (void) _initVideo();

    (void) _initQmlRootWindow();

    _initAudio();
    FollowMe::instance()->init();
    MAVLinkProtocol::instance()->setTelemetryLoggingEnabled(true);
    LinkManager::instance()->init();
    LinkManager::instance()->startAutoConnect();
    GPSManager* const gps = GPSManager::instance();
    gps->positionManager()->setPlatformSourceFactory([](QObject* parent) { return QGCCorePlugin::instance()->createPositionSource(parent); });
    auto* const vehicleGga = new NTRIPVehicleGgaSource(gps->scheduler(), gps->ntrip());
    vehicleGga->attach(gps->ntrip());
    gps->init();
    VideoManager::instance()->init(mainRootWindow());
    TerrainDataMonitor::instance()->check();

    // Set the window icon now that custom plugin has a chance to override it
#ifdef Q_OS_LINUX
    QUrl windowIcon = QUrl("qrc:/res/qgroundcontrol.ico");
    windowIcon = _qmlAppEngine->interceptUrl(windowIcon, QQmlAbstractUrlInterceptor::UrlString);
    // The interceptor needs "qrc:/path" but QIcon expects ":/path"
    setWindowIcon(QIcon(":" + windowIcon.path()));
#endif

    // Safe to show popup error messages now that main window is created
    _showErrorsInToolbar = true;

#ifdef Q_OS_LINUX
#ifndef Q_OS_ANDROID
#ifndef QGC_NO_SERIAL_LINK
    // Determine if we have the correct permissions to access USB serial devices
    QFile permFile("/etc/group");
    if (permFile.open(QIODevice::ReadOnly)) {
        while (!permFile.atEnd()) {
            const QString line = permFile.readLine();
            if (line.contains("dialout") && !line.contains(getenv("USER"))) {
                permFile.close();
                showAppMessage(tr(
                    "The current user does not have the correct permissions to access serial devices. "
                    "You should also remove modemmanager since it also interferes.<br/><br/>"
                    "If you are using Ubuntu, execute the following commands to fix these issues:<br/>"
                    "<pre>sudo usermod -a -G dialout $USER<br/>"
                    "sudo apt-get remove modemmanager</pre>"));
                break;
            }
        }
        permFile.close();
    }
#endif
#endif
#endif

    MAVLinkProtocol::removeOrphanedLogFiles();

    // Load known link configurations
    LinkManager::instance()->loadLinkConfigurationList();
    QGCCorePlugin::instance()->linkConfigurationsLoaded(LinkManager::instance());

    // Probe for joysticks
    JoystickManager::instance()->init();

    if (_settingsUpgraded) {
        showAppMessage(tr("The format for %1 saved settings has been modified. "
                          "Your saved settings have been reset to defaults.")
                           .arg(applicationName()));
    }

    // Connect links with flag AutoconnectLink
    LinkManager::instance()->startAutoConnectedLinks();

#ifndef QGC_DAILY_BUILD
    QGCVersionCheck::instance()->start();
#endif
}

void QGCApplication::_reportMissingParameter(int componentId, const QString& name)
{
    const QPair<int, QString> missingParam(componentId, name);

    if (!_missingParams.contains(missingParam)) {
        _missingParams.append(missingParam);
    }
    _missingParamsDelayedDisplayTimer.start();
}

void QGCApplication::_missingParamsDisplay()
{
    if (_missingParams.isEmpty()) {
        return;
    }

    QString params;
    for (QPair<int, QString>& missingParam : _missingParams) {
        const QString param = QStringLiteral("%1:%2").arg(missingParam.first).arg(missingParam.second);
        if (params.isEmpty()) {
            params += param;
        } else {
            params += QStringLiteral(", %1").arg(param);
        }
    }
    _missingParams.clear();

    showAppMessage(tr("Parameters are missing from firmware. You may be running a version of firmware which is not "
                      "fully supported or your firmware has a bug in it. Missing params: %1")
                       .arg(params));
}

QObject* QGCApplication::_rootQmlObject()
{
    if (_qmlAppEngine && _qmlAppEngine->rootObjects().size()) {
        return _qmlAppEngine->rootObjects()[0];
    }

    return nullptr;
}

void QGCApplication::showCriticalVehicleMessage(const QString& message)
{
    // PreArm messages are handled by Vehicle and shown in Map
    if (message.startsWith(QStringLiteral("PreArm")) || message.startsWith(QStringLiteral("preflight"), Qt::CaseInsensitive)) {
        return;
    }

    QObject* const rootQmlObject = _rootQmlObject();
    if (rootQmlObject && _showErrorsInToolbar) {
        QVariant varReturn;
        QVariant varMessage = QVariant::fromValue(message);
        QMetaObject::invokeMethod(rootQmlObject, "showCriticalVehicleMessage", Q_RETURN_ARG(QVariant, varReturn), Q_ARG(QVariant, varMessage));
    } else if (!_showErrorsInToolbar) {
        qCDebug(QGCApplicationLog) << "No UI for critical vehicle message:" << message;
    } else {
        qCWarning(QGCApplicationLog) << "Internal error";
    }
}

void QGCApplication::showAppMessage(const QString& message, const QString& title)
{
    const QString dialogTitle = title.isEmpty() ? applicationName() : title;

    // Logged under QGCAppMessageLog so tests can assert expected dialogs via
    // expectAppMessage() without matching against the general QGCApplication category.
    qCDebug(QGCAppMessageLog) << "showAppMessage:" << dialogTitle << "-" << message;
    if (_unitTestRun && !_qmlAppEngine) {
        // Headless test: there is no QML root to host the dialog and the delayed-message
        // timer would retry forever, so the log is the only record.
        return;
    }

    QObject* const rootQmlObject = _rootQmlObject();
    if (rootQmlObject) {
        QVariant varReturn;
        QVariant varMessage = QVariant::fromValue(message);
        QMetaObject::invokeMethod(rootQmlObject, "_showMessageDialog", Q_RETURN_ARG(QVariant, varReturn), Q_ARG(QVariant, dialogTitle), Q_ARG(QVariant, varMessage));
    } else {
        // UI isn't ready yet
        _delayedAppMessages.append(QPair<QString, QString>(dialogTitle, message));
        QTimer::singleShot(200, this, &QGCApplication::_showDelayedAppMessages);
    }
}

bool QGCApplication::_rebootMessageDebounced()
{
    const QTime currentTime = QTime::currentTime();
    const QTime previousTime = _lastRebootMessageTime;
    _lastRebootMessageTime = currentTime;

    return previousTime.isValid() && (previousTime.msecsTo(currentTime) < (60 * 1000 * 2));
}

void QGCApplication::showRebootAppMessage(const QString& message, const QString& title)
{
    if (_rebootMessageDebounced()) {
        return;
    }

    showAppMessage(message, title);
}

void QGCApplication::_showDelayedAppMessages()
{
    if (_rootQmlObject()) {
        for (const QPair<QString, QString>& appMsg : _delayedAppMessages) {
            showAppMessage(appMsg.second, appMsg.first);
        }
        _delayedAppMessages.clear();
    } else {
        QTimer::singleShot(200, this, &QGCApplication::_showDelayedAppMessages);
    }
}

QQuickWindow* QGCApplication::mainRootWindow()
{
    if (!_mainRootWindow) {
        _mainRootWindow = qobject_cast<QQuickWindow*>(_rootQmlObject());
    }

    return _mainRootWindow;
}

void QGCApplication::_closeWithoutConfirmation()
{
    // finishCloseProcess() ends by closing the main window, with which the application quits.
    if (!_mainRootWindow || !QMetaObject::invokeMethod(_mainRootWindow, "finishCloseProcess")) {
        quit();
    }
}

void QGCApplication::qmlAttemptWindowClose()
{
    if (_rootQmlObject()) {
        QMetaObject::invokeMethod(_rootQmlObject(), "attemptWindowClose");
    }
}

QT_WARNING_PUSH

QT_WARNING_DISABLE_DEPRECATED
bool QGCApplication::compressEvent(QEvent* event, QObject* receiver, QPostEventList* postedEvents)
{
    // Other threads post events through here too, and the registered signals belong to the main thread
    if (event->type() != QEvent::MetaCall || !QThread::isMainThread()) {
        return QGuiApplication::compressEvent(event, receiver, postedEvents);
    }

    const QMetaCallEvent* mce = static_cast<QMetaCallEvent*>(event);
    if (!mce->sender() || !QGC::isCompressedSignal(mce->sender()->metaObject(), mce->signalId())) {
        return QGuiApplication::compressEvent(event, receiver, postedEvents);
    }

    for (QPostEventList::iterator it = postedEvents->begin(); it != postedEvents->end(); ++it) {
        QPostEvent& cur = *it;
        if (cur.receiver != receiver || cur.event == 0 || cur.event->type() != event->type()) {
            continue;
        }
        const QMetaCallEvent* cur_mce = static_cast<QMetaCallEvent*>(cur.event);
        if (cur_mce->sender() != mce->sender() || cur_mce->signalId() != mce->signalId() || cur_mce->id() != mce->id()) {
            continue;
        }

        /* Keep The Newest Call */
        // We can't merely qSwap the existing posted event with the new one, since QEvent
        // keeps track of whether it has been posted. Deletion of a formerly posted event
        // takes the posted event list mutex and does a useless search of the posted event
        // list upon deletion. We thus clear the QEvent::posted flag before deletion.
        struct EventHelper : private QEvent
        {
            static void clearPostedFlag(QEvent* ev)
            {
                (&static_cast<EventHelper*>(ev)->t)[1] &= ~0x8001;  // Hack to clear QEvent::posted
            }
        };

        EventHelper::clearPostedFlag(cur.event);
        delete cur.event;
        cur.event = event;
        return true;
    }

    return false;
}

QT_WARNING_POP

bool QGCApplication::event(QEvent* e)
{
    if (e->type() == QEvent::Quit) {
        if (!_mainRootWindow) {
            return QGuiApplication::event(e);
        }
        // On OSX if the user selects Quit from the menu (or Command-Q) the ApplicationWindow does not signal closing.
        // Instead you get a Quit event here only. This in turn causes the standard QGC shutdown sequence to not run. So
        // in this case we close the window ourselves such that the signal is sent and the normal shutdown sequence
        // runs.
        const bool forceClose = _mainRootWindow->property("_forceClose").toBool();
        qCDebug(QGCApplicationLog) << "Quit event" << forceClose;
        // forceClose
        //  true:   Standard QGC shutdown sequence is complete. Let the app quit normally by falling through to the base
        //  class processing. false:  QGC shutdown sequence has not been run yet. Don't let this event close the app
        //  yet. Close the main window to kick off the normal shutdown.
        if (!forceClose) {
            //
            _mainRootWindow->close();
            e->ignore();
            return true;
        }
    }

    return QGuiApplication::event(e);
}

void QGCApplication::_provideImages(Vehicle* vehicle)
{
    (void) connect(vehicle, &Vehicle::imageReceived, this, [this, vehicle](const QImage& image) {
        if (!_qmlAppEngine) {
            return;
        }
        if (auto* const provider = dynamic_cast<QGCImageProvider*>(_qmlAppEngine->imageProvider(_qgcImageProviderId))) {
            provider->setImage(image, vehicle->id());
        }
    });
}

QString QGCApplication::testRunName(const QString& test)
{
    // It names files, so without a function or data row, as in suite::function:row
    const QString suite = test.section(QLatin1StringView("::"), 0, 0);
    // The process ID keeps apart copies of a suite that run at once, such as its shards or those of another checkout
    const QString name = QStringLiteral("%1_unittest_").arg(QGC_APP_NAME);
    return (suite.isEmpty() ? name : (name + suite + QLatin1Char('_'))) + QString::number(QCoreApplication::applicationPid());
}

void QGCApplication::removeTestRunData()
{
    const QSettings settings;
    const QString settingsFile = settings.fileName();
    if (QFile::exists(settingsFile)) {
        if (QFile::remove(settingsFile)) {
            qCDebug(QGCApplicationLog) << "Removed test run settings file:" << settingsFile;
        } else {
            qCWarning(QGCApplicationLog) << "Failed to remove test run settings file:" << settingsFile;
        }
    }

    for (const auto location : {QStandardPaths::AppConfigLocation, QStandardPaths::CacheLocation}) {
        QDir dir(QStandardPaths::writableLocation(location));
        if (dir.exists() && isTestRunDirectory(dir)) {
            if (dir.removeRecursively()) {
                qCDebug(QGCApplicationLog) << "Removed test run directory:" << dir.absolutePath();
            } else {
                qCWarning(QGCApplicationLog) << "Failed to remove test run directory:" << dir.absolutePath();
            }
        }
    }
}

void QGCApplication::shutdown()
{
    GPSManager::instance()->shutdown();
    qCDebug(QGCApplicationLog) << "Exit";

    if (_videoManagerInitialized) {
        VideoManager::instance()->cleanup();
    }

    // Engines from createQmlApplicationEngine must die through the destroy hook so the plugin
    // can release per-engine state; parent-based teardown in ~QGCApplication would bypass it.
    if (_qmlAppEngine) {
        QGCCorePlugin::instance()->destroyQmlApplicationEngine(_qmlAppEngine);
        _qmlAppEngine = nullptr;
    }

    QGCCorePlugin::instance()->cleanup();

    // Close the tile cache database while the application object exists (the map engine is otherwise
    // destroyed after it) and before test runs remove the cache directory holding it.
    QGCMapEngine::closeInstance();

    if (_unitTestRun || _simpleBootTest) {
        removeTestRunData();

        QDir appDir(SettingsManager::instance()->appSettings()->savePath()->rawValue().toString());
        if (appDir.exists() && isTestRunDirectory(appDir)) {
            if (appDir.removeRecursively()) {
                qCDebug(QGCApplicationLog) << "Removed test run app data directory:" << appDir.absolutePath();
            } else {
                qCWarning(QGCApplicationLog) << "Failed to remove test run app data directory:" << appDir.absolutePath();
            }
        }
    }

    // This is bad, but currently qobject inheritances are incorrect and cause crashes on exit without
    delete _qmlAppEngine;
}
