#pragma once

#include <QtCore/QObject>
#include <QtCore/QVariantList>
#include <QtQmlIntegration/qqmlintegration.h>

#include "QGCPalette.h"

class ComplexMissionItem;
class FactMetaData;
class LinkInterface;
class LinkManager;
class PlanCreator;
class PlanMasterController;
class QFile;
class QGCOptions;
class QGeoPositionInfoSource;
class QmlObjectListModel;
class QQmlApplicationEngine;
class SettingsManager;
class Vehicle;
class VideoReceiver;
class FactValueGrid;
typedef struct __mavlink_message mavlink_message_t;

/// \brief Extension mechanism for generic, non-firmware-specific customization of QGC.
///
/// QGCCorePlugin is the extension point for custom builds that need to modify QGC
/// as a whole, rather than for behavior that varies by firmware type (which belongs
/// in FirmwarePlugin). Override its virtual methods to add or replace UI pages,
/// Flight Map items, toolbar indicators, video pipeline components, plan file
/// hooks, and other application-level behavior. The base class provides the
/// standard QGC implementation; custom builds subclass it and register the
/// subclass before \c QGCApplication starts up.
///
class QGCCorePlugin : public QObject
{
    Q_OBJECT
    QML_UNCREATABLE("")
    Q_MOC_INCLUDE("QGCOptions.h")
    Q_MOC_INCLUDE("QmlObjectListModel.h")

    // clang-format off
    Q_PROPERTY(int                       defaultSettings                    READ   defaultSettings                    CONSTANT)
    Q_PROPERTY(int                       initialSetupPromptId               MEMBER kInitialSetupPromptId              CONSTANT)
    Q_PROPERTY(QString                   showAdvancedUIMessage              READ   showAdvancedUIMessage              CONSTANT)
    Q_PROPERTY(QString                   stableDownloadUrl                  READ   stableDownloadUrl                  CONSTANT)
    Q_PROPERTY(QVariantList              analyzePages                       READ   analyzePages                       CONSTANT)
    Q_PROPERTY(QVariantList              toolBarIndicators                  READ   toolBarIndicators                  CONSTANT)
    Q_PROPERTY(bool                      showInitialSetupVehiclePreferences READ   showInitialSetupVehiclePreferences CONSTANT)
    Q_PROPERTY(bool                      showInitialSetupMeasurementUnits   READ   showInitialSetupMeasurementUnits   CONSTANT)
    Q_PROPERTY(bool                      showInitialSetupLanguage           READ   showInitialSetupLanguage           CONSTANT)
    Q_PROPERTY(const QGCOptions*         options                            READ   options                            CONSTANT)
    Q_PROPERTY(const QmlObjectListModel* customGeoMapItems                  READ   customGeoMapItems                  CONSTANT)

    Q_PROPERTY(bool showAdvancedUI READ showAdvancedUI WRITE _setShowAdvancedUI NOTIFY showAdvancedUIChanged)
    Q_PROPERTY(bool showTouchAreas READ showTouchAreas WRITE _setShowTouchAreas NOTIFY showTouchAreasChanged)
    // clang-format on

public:
    explicit QGCCorePlugin(QObject* parent = nullptr);
    virtual ~QGCCorePlugin();

    static QGCCorePlugin* instance();

    /// Installed before the first settings or plugin lookup. Custom overrides may call the base implementations.
    struct ApplicationServices
    {
        QGCCorePlugin* (*customInstance)() = nullptr;
        bool (*showVehiclePreferences)() = nullptr;
        QObject* (*joystickManager)() = nullptr;
        void (*createGridDefaults)(FactValueGrid*) = nullptr;
        VideoReceiver* (*createVideoReceiver)(QObject*) = nullptr;
        QVariantList (*complexMissionItemNames)(Vehicle*) = nullptr;
        QList<PlanCreator*> (*planCreators)(PlanMasterController*) = nullptr;
        ComplexMissionItem* (*createComplexMissionItem)(const QString&, PlanMasterController*, bool, const QString&) = nullptr;
    };
    static void setApplicationServices(const ApplicationServices& services);

    virtual void init() {}
    virtual void cleanup() {}

    /// Called at boot after saved link configurations are loaded and before auto-connect links are started
    virtual void linkConfigurationsLoaded(LinkManager* linkManager) { Q_UNUSED(linkManager); }

    /// The list of pages/buttons under the Analyze Menu
    /// @return A list of QmlPageInfo
    virtual const QVariantList& analyzePages();

    /// The default settings panel to show
    /// @return The settings index
    virtual int defaultSettings() { return 0; }

    /// Global options
    /// @return An instance of QGCOptions
    virtual QGCOptions* options();

    /// Allows the core plugin to override the visibility for a settings group
    ///     @param name - SettingsGroup name
    /// @return true: Show settings ui, false: Hide settings ui
    virtual bool overrideSettingsGroupVisibility(const QString& name)
    {
        Q_UNUSED(name);
        return true;
    }

    /// Allows the core plugin to override the meta data before the fact is created.
    ///     @param settingsGroup - QSettings group which contains this item
    ///     @param metaData - MetaData for setting fact
    ///     @param userVisible - true: Setting should be visible in ui, false: Setting should not be shown in ui (default value will be used as value)
    /// If not overridden, metaData and userVisible are left unchanged.
    virtual void adjustSettingMetaData(const QString& settingsGroup, FactMetaData& metaData, bool& userVisible);

    /// Called at the end of SettingsManager::init. Override to register custom build
    /// settings groups via SettingsManager::registerCustomSettingsGroup so generated
    /// settings pages can reference them as QGroundControl.settingsManager.<accessor>.
    virtual void registerCustomSettings(SettingsManager* settingsManager) { Q_UNUSED(settingsManager); }

    /// @return The message to show to the user when they are prompted to confirm turning on advanced ui.
    virtual QString showAdvancedUIMessage() const;

    /// @return true if the initial setup prompt should show vehicle preferences.
    virtual bool showInitialSetupVehiclePreferences() const;

    /// @return true if the initial setup prompt should show measurement units.
    virtual bool showInitialSetupMeasurementUnits() const;

    /// @return true if the initial setup prompt should show the language selector.
    virtual bool showInitialSetupLanguage() const;

    /// @return An instance of an alternate position source (or NULL if not available)
    virtual QGeoPositionInfoSource* createPositionSource(QObject* parent)
    {
        Q_UNUSED(parent);
        return nullptr;
    }

    /// Allows a plugin to override the specified color name from the palette
    virtual void paletteOverride(const QString& colorName, QGCPalette::PaletteColorInfo_t& colorInfo)
    {
        Q_UNUSED(colorName);
        Q_UNUSED(colorInfo);
    };

    virtual void factValueGridCreateDefaultSettings(FactValueGrid* factValueGrid);

    /// Allows the plugin to override or get access to the QmlApplicationEngine to do things like add import
    /// path or stuff things into the context prior to window creation.
    virtual QQmlApplicationEngine* createQmlApplicationEngine(QObject* parent);

    /// Symmetric counterpart to createQmlApplicationEngine. Engines obtained from the create hook
    /// must be destroyed through this hook so the plugin can release any per-engine state it
    /// attached at creation (url interceptors, etc) before the engine goes away.
    virtual void destroyQmlApplicationEngine(QQmlApplicationEngine* qmlEngine);

    /// Allows the plugin to override the creation of the root (native) window.
    virtual void createRootWindow(QQmlApplicationEngine* qmlEngine);

    /// Creates the receiver of every network video stream; USB cameras don't use it. The default follows the Video
    /// backend setting (VideoBackend::createReceiver()). An override is asked whatever that setting.
    virtual VideoReceiver* createVideoReceiver(QObject* parent);

    /// Allows the plugin to see all mavlink traffic to a vehicle
    /// @return true: Allow vehicle to continue processing, false: Vehicle should not process message
    virtual bool mavlinkMessage(Vehicle* vehicle, LinkInterface* link, const mavlink_message_t& message)
    {
        Q_UNUSED(vehicle);
        Q_UNUSED(link);
        Q_UNUSED(message);
        return true;
    }

    /// Allows custom builds to add custom items to the Fly View map. Objects put into QmlObjectListModel should derive
    /// from QmlComponentInfo and set the url property. Each component is created in the map with its customMapObject,
    /// scene and surfaceModel properties set, so its root should be a GeoMapItem (or declare those properties and pass
    /// scene/surfaceModel on to GeoMap items).
    virtual const QmlObjectListModel* customGeoMapItems();

    /// Allows custom builds to add custom items to the plan file before the document is created.
    virtual void preSaveToJson(PlanMasterController* pController, QJsonObject& json)
    {
        Q_UNUSED(pController);
        Q_UNUSED(json);
    }
    /// Allows custom builds to add custom items to the plan file after the document is created.
    virtual void postSaveToJson(PlanMasterController* pController, QJsonObject& json)
    {
        Q_UNUSED(pController);
        Q_UNUSED(json);
    }

    /// Allows custom builds to add custom items to the mission section of the plan file before the item is created.
    virtual void preSaveToMissionJson(PlanMasterController* pController, QJsonObject& missionJson)
    {
        Q_UNUSED(pController);
        Q_UNUSED(missionJson);
    }
    /// Allows custom builds to add custom items to the mission section of the plan file after the item is created.
    virtual void postSaveToMissionJson(PlanMasterController* pController, QJsonObject& missionJson)
    {
        Q_UNUSED(pController);
        Q_UNUSED(missionJson);
    }

    /// Allows custom builds to load custom items from the plan file before the document is parsed.
    virtual void preLoadFromJson(PlanMasterController* pController, QJsonObject& json)
    {
        Q_UNUSED(pController);
        Q_UNUSED(json);
    }
    /// Allows custom builds to load custom items from the plan file after the document is parsed.
    virtual void postLoadFromJson(PlanMasterController* pController, QJsonObject& json)
    {
        Q_UNUSED(pController);
        Q_UNUSED(json);
    }

    /// Returns the url to download the stable version check file. Return QString() to indicate no version check should be performed.
    /// Default QGC mainline implemenentation returns QGC Stable file location. Default QGC custom build code returns QString().
    /// Custom builds can override to turn on and provide their own location.
    /// The contents of this file should be a single line in the form:
    ///     v3.4.4
    /// This indicates the latest stable version number.
#ifdef QGC_CUSTOM_BUILD
    virtual QString stableVersionCheckFileUrl() const { return QString(); }
#else
    virtual QString stableVersionCheckFileUrl() const { return QStringLiteral("https://s3-us-west-2.amazonaws.com/qgroundcontrol/latest/QGC.version.txt"); }
#endif

    /// Returns the full URL (including scheme) opened by the Update button and the new version dialog link.
    /// Custom builds must override to provide their own location.
    virtual QString stableDownloadUrl() const { return QStringLiteral("https://qgroundcontrol.com"); }

    /// Returns the complex mission items to display in the Plan UI.
    /// Each entry in the list is a QVariantMap with keys:
    ///   "canonicalName"  - untranslated key used with insertComplexMissionItem()
    ///   "translatedName" - user-visible display string (already translated)
    /// The base class builds and returns the default set. Custom builds should
    /// override this method, call the base class to get the defaults, modify as
    /// needed, and return the result. When adding a new entry, set both keys and
    /// override createComplexMissionItem() to handle the new canonicalName.
    /// @param vehicle Vehicle for which the list is being built
    /// @return Complex items to be made available to user
    virtual QVariantList complexMissionItemNames(Vehicle* vehicle);

    /// Factory for creating custom complex mission items.
    /// Called by MissionController when the canonicalName/complexItemType is not one of the
    /// built-in types (Survey, CorridorScan, StructureScan, FixedWingLanding, VTOLLanding).
    /// For JSON load, the returned item has load() called on it immediately afterward.
    ///     @param complexItemType  The canonicalName / jsonComplexItemTypeValue identifying the item
    ///     @param masterController PlanMasterController for the item
    ///     @param flyView          true if creating for fly view (read-only)
    ///     @param kmlOrShpFile     Optional KML/SHP file to initialize from; QString() if none
    /// @return New item (caller takes ownership), or nullptr if the type is not handled
    virtual ComplexMissionItem* createComplexMissionItem(const QString& complexItemType, PlanMasterController* masterController, bool flyView,
                                                         const QString& kmlOrShpFile = QString());

    /// Returns the list of plan creators to show when creating a new plan.
    /// Custom builds can override to provide their own set of plan creators.
    /// @param planMasterController The plan master controller for the plan being created
    /// @return Plan creators to show. Caller takes ownership.
    virtual QList<PlanCreator*> planCreators(PlanMasterController* planMasterController);

    /// Returns the standard list of first run prompt ids for possible display. Actual display is based on the
    /// current AppSettings::firstRunPromptIds value. The order of this list also determines the order the prompts
    /// will be displayed in.
    virtual QList<int> firstRunPromptStdIds();

    /// Returns the custom build list of first run prompt ids for possible display. Actual display is based on the
    /// current AppSettings::firstRunPromptIds value. The order of this list also determines the order the prompts
    /// will be displayed in.
    virtual QList<int> firstRunPromptCustomIds() { return QList<int>(); }

    /// Returns the resource which contains the specified first run prompt for display
    Q_INVOKABLE virtual QString firstRunPromptResource(int id) const;

    /// Returns the list of toolbar indicators which are not related to a vehicle
    /// @return A list of QUrl with the indicators
    virtual const QVariantList& toolBarIndicators();

    /// Returns a true if xml definition file of a providen camera name exists, and loads it to file argument, to allow definition files to be loaded from resources
    virtual bool getOfflineCameraDefinitionFile(const QString& cameraName, QFile& file)
    {
        Q_UNUSED(cameraName);
        Q_UNUSED(file);
        return false;
    }

    struct JoystickAction
    {
        QString name;
        bool canRepeat = false;
    };
    virtual QList<JoystickAction> joystickActions() { return {}; }

    /// Returns the list of first run prompt ids which need to be displayed according to current settings
    Q_INVOKABLE QVariantList firstRunPromptsToShow();

    bool showTouchAreas() const { return _showTouchAreas; }
    bool showAdvancedUI() const { return _showAdvancedUI; }

    // Standard first run prompt ids
    static constexpr int kInitialSetupPromptId = 3;

    // Custom builds can start there first run prompt ids from here
    static constexpr int kFirstRunPromptIdsFirstCustomId = 10000;

signals:
    void showTouchAreasChanged(bool showTouchAreas);
    void showAdvancedUIChanged(bool showAdvancedUI);

protected:
    bool _showTouchAreas = false;
    bool _showAdvancedUI = true;

private:
    void _setShowTouchAreas(bool show);
    void _setShowAdvancedUI(bool show);

    QGCOptions* _defaultOptions = nullptr;
    QmlObjectListModel* _emptyCustomGeoMapItems = nullptr;
};
