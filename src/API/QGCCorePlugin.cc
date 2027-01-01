#include "QGCCorePlugin.h"

#include <QtCore/QApplicationStatic>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlContext>

#if defined(Q_OS_ANDROID) && !defined(QGC_NO_SERIAL_LINK)
#include "AndroidSerialAccess.h"
#endif
#include "AppSettings.h"
#include "FactMetaData.h"
#include "QGCLoggingCategory.h"
#include "QGCOptions.h"
#include "QmlComponentInfo.h"
#include "QmlObjectListModel.h"
#include "SettingsManager.h"

QGC_LOGGING_CATEGORY(QGCCorePluginLog, "API.QGCCorePlugin");

Q_APPLICATION_STATIC(QGCCorePlugin, _qgcCorePluginInstance);

namespace {

QGCCorePlugin::ApplicationServices applicationServices;

}  // namespace

QGCCorePlugin::QGCCorePlugin(QObject* parent)
    : QObject(parent)
    , _defaultOptions(new QGCOptions(this))
    , _emptyCustomGeoMapItems(new QmlObjectListModel(this))
{
    qCDebug(QGCCorePluginLog) << this;
}

QGCCorePlugin::~QGCCorePlugin()
{
    qCDebug(QGCCorePluginLog) << this;
}

QGCCorePlugin* QGCCorePlugin::instance()
{
    return applicationServices.customInstance ? applicationServices.customInstance() : _qgcCorePluginInstance();
}

void QGCCorePlugin::setApplicationServices(const ApplicationServices& services)
{
    applicationServices = services;
}

const QVariantList& QGCCorePlugin::analyzePages()
{
    // Log Viewer is excluded on mobile (Android/iOS) because parsing large log files
    // (e.g. 900 MB ULog files with 1000+ fields) exhausts the mobile heap, causing
    // OOM crashes. Proper mobile support requires time-bucketed downsampling and will
    // be addressed in a future major release.
#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
    static const QVariantList analyzeList = {
#else
    static const QVariantList analyzeList = {
        QVariant::fromValue(new QmlComponentInfo(tr("Log Viewer"), QUrl::fromUserInput(QStringLiteral("qrc:/qml/QGroundControl/AnalyzeView/LogViewer/LogViewerPage.qml")),
                                                 QUrl::fromUserInput(QStringLiteral("qrc:/qmlimages/MAVLinkInspector.svg")))),
#endif
        QVariant::fromValue(new QmlComponentInfo(tr("Onboard Logs"), QUrl::fromUserInput(QStringLiteral("qrc:/qml/QGroundControl/AnalyzeView/OnboardLogs/OnboardLogPage.qml")),
                                                 QUrl::fromUserInput(QStringLiteral("qrc:/qmlimages/OnboardLogIcon.svg")), nullptr, true /* requiresVehicle */)),
        QVariant::fromValue(new QmlComponentInfo(tr("GeoTag Images"), QUrl::fromUserInput(QStringLiteral("qrc:/qml/QGroundControl/AnalyzeView/GeoTag/GeoTagPage.qml")),
                                                 QUrl::fromUserInput(QStringLiteral("qrc:/qml/QGroundControl/AnalyzeView/GeoTag/GeoTagIcon.svg")))),
        QVariant::fromValue(new QmlComponentInfo(tr("GNSS Receiver"), QUrl::fromUserInput(QStringLiteral("qrc:/qml/QGroundControl/GPS/Analyze/GNSSPage.qml")),
                                                 QUrl::fromUserInput(QStringLiteral("qrc:/qmlimages/GPS.svg")))),
        QVariant::fromValue(new QmlComponentInfo(
            tr("Video Recordings"), QUrl::fromUserInput(QStringLiteral("qrc:/qml/QGroundControl/AnalyzeView/VideoRecordings/VideoRecordingsPage.qml")),
            QUrl::fromUserInput(QStringLiteral("qrc:/qmlimages/camera_video.svg")))),
        QVariant::fromValue(new QmlComponentInfo(
            tr("MAVLink Console"), QUrl::fromUserInput(QStringLiteral("qrc:/qml/QGroundControl/AnalyzeView/MAVLinkConsole/MAVLinkConsolePage.qml")),
            QUrl::fromUserInput(QStringLiteral("qrc:/qmlimages/MAVLinkConsoleIcon.svg")), nullptr, true /* requiresVehicle */)),
        QVariant::fromValue(new QmlComponentInfo(
            tr("MAVLink Inspector"), QUrl::fromUserInput(QStringLiteral("qrc:/qml/QGroundControl/AnalyzeView/MAVLinkInspector/MAVLinkInspectorPage.qml")),
            QUrl::fromUserInput(QStringLiteral("qrc:/qmlimages/MAVLinkInspector.svg")), nullptr, true /* requiresVehicle */)),
        QVariant::fromValue(new QmlComponentInfo(tr("Vibration"), QUrl::fromUserInput(QStringLiteral("qrc:/qml/QGroundControl/AnalyzeView/Vibration/VibrationPage.qml")),
                                                 QUrl::fromUserInput(QStringLiteral("qrc:/qmlimages/VibrationPageIcon")), nullptr, true /* requiresVehicle */)),
    };

    return analyzeList;
}

QGCOptions* QGCCorePlugin::options()
{
    return _defaultOptions;
}

const QmlObjectListModel* QGCCorePlugin::customGeoMapItems()
{
    return _emptyCustomGeoMapItems;
}

void QGCCorePlugin::adjustSettingMetaData(const QString& settingsGroup, FactMetaData& metaData, bool& userVisible)
{
    if (settingsGroup == AppSettings::settingsGroup) {
        if (metaData.name() == AppSettings::indoorPaletteName) {
            QVariant outdoorPalette;
#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
            outdoorPalette = 0;
#else
            outdoorPalette = 1;
#endif
            metaData.setRawDefaultValue(outdoorPalette);
            return;
        }
#ifndef Q_OS_ANDROID
        else if (metaData.name() == AppSettings::androidDontSaveToSDCardName) {
            userVisible = false;
            return;
        }
#endif
        else if (metaData.name() == AppSettings::androidUsePosixSerialName) {
#if defined(Q_OS_ANDROID) && !defined(QGC_NO_SERIAL_LINK)
            // Only show when the device actually exposes accessible serial device nodes
            userVisible = AndroidSerialAccess::hasPosixSerialPorts();
#else
            userVisible = false;
#endif
            return;
        }
    }
}

QString QGCCorePlugin::showAdvancedUIMessage() const
{
    return tr(
        "WARNING: You are about to enter Advanced Mode. "
        "If used incorrectly, this may cause your vehicle to malfunction thus voiding your warranty. "
        "You should do so only if instructed by customer support. "
        "Are you sure you want to enable Advanced Mode?");
}

bool QGCCorePlugin::showInitialSetupVehiclePreferences() const
{
    return !applicationServices.showVehiclePreferences || applicationServices.showVehiclePreferences();
}

bool QGCCorePlugin::showInitialSetupMeasurementUnits() const
{
    return true;
}

bool QGCCorePlugin::showInitialSetupLanguage() const
{
    return true;
}

void QGCCorePlugin::factValueGridCreateDefaultSettings(FactValueGrid* factValueGrid)
{
    if (factValueGrid && applicationServices.createGridDefaults) {
        applicationServices.createGridDefaults(factValueGrid);
    }
}

QQmlApplicationEngine* QGCCorePlugin::createQmlApplicationEngine(QObject* parent)
{
    QQmlApplicationEngine* const qmlEngine = new QQmlApplicationEngine(parent);
    qmlEngine->addImportPath(QStringLiteral("qrc:/qml"));
    if (applicationServices.joystickManager) {
        qmlEngine->rootContext()->setContextProperty(QStringLiteral("joystickManager"), applicationServices.joystickManager());
    }
    return qmlEngine;
}

void QGCCorePlugin::destroyQmlApplicationEngine(QQmlApplicationEngine* qmlEngine)
{
    delete qmlEngine;
}

void QGCCorePlugin::createRootWindow(QQmlApplicationEngine* qmlEngine)
{
    qmlEngine->load(QUrl(QStringLiteral("qrc:/qml/QGroundControl/MainWindow.qml")));
}

VideoReceiver* QGCCorePlugin::createVideoReceiver(QObject* parent)
{
    return applicationServices.createVideoReceiver ? applicationServices.createVideoReceiver(parent) : nullptr;
}

const QVariantList& QGCCorePlugin::toolBarIndicators()
{
    static const QVariantList toolBarIndicatorList = QVariantList({
        QVariant::fromValue(QUrl::fromUserInput(QStringLiteral("qrc:/qml/QGroundControl/Toolbar/GPSIndicator.qml"))),
    });

    return toolBarIndicatorList;
}

QList<int> QGCCorePlugin::firstRunPromptStdIds()
{
    if (showInitialSetupVehiclePreferences() || showInitialSetupMeasurementUnits() || showInitialSetupLanguage()) {
        return {kInitialSetupPromptId};
    }

    return {};
}

QVariantList QGCCorePlugin::firstRunPromptsToShow()
{
    QList<int> rgIdsToShow;

    rgIdsToShow.append(firstRunPromptStdIds());
    rgIdsToShow.append(firstRunPromptCustomIds());

    const QList<int> rgAlreadyShownIds = AppSettings::firstRunPromptsIdsVariantToList(SettingsManager::instance()->appSettings()->firstRunPromptIdsShown()->rawValue());
    for (int idToRemove : rgAlreadyShownIds) {
        (void) rgIdsToShow.removeOne(idToRemove);
    }

    QVariantList rgVarIdsToShow;
    for (int id : rgIdsToShow) {
        rgVarIdsToShow.append(id);
    }

    return rgVarIdsToShow;
}

QString QGCCorePlugin::firstRunPromptResource(int id) const
{
    switch (id) {
    case kInitialSetupPromptId:
        return QStringLiteral("/qml/QGroundControl/FirstRunPromptDialogs/InitialSetupPrompt.qml");
    default:
        return QString();
    }
}

void QGCCorePlugin::_setShowTouchAreas(bool show)
{
    if (show != _showTouchAreas) {
        _showTouchAreas = show;
        emit showTouchAreasChanged(show);
    }
}

void QGCCorePlugin::_setShowAdvancedUI(bool show)
{
    if (show != _showAdvancedUI) {
        _showAdvancedUI = show;
        emit showAdvancedUIChanged(show);
    }
}

QVariantList QGCCorePlugin::complexMissionItemNames(Vehicle* vehicle)
{
    return applicationServices.complexMissionItemNames ? applicationServices.complexMissionItemNames(vehicle) : QVariantList{};
}

QList<PlanCreator*> QGCCorePlugin::planCreators(PlanMasterController* planMasterController)
{
    return applicationServices.planCreators ? applicationServices.planCreators(planMasterController) : QList<PlanCreator*>{};
}

ComplexMissionItem* QGCCorePlugin::createComplexMissionItem(const QString& complexItemType, PlanMasterController* masterController, bool flyView, const QString& kmlOrShpFile)
{
    if (applicationServices.createComplexMissionItem) {
        if (auto* const item = applicationServices.createComplexMissionItem(complexItemType, masterController, flyView, kmlOrShpFile)) {
            return item;
        }
    }
    qCWarning(QGCCorePluginLog) << "QGCCorePlugin::createComplexMissionItem - Unknown complex item type:" << complexItemType;
    return nullptr;
}
