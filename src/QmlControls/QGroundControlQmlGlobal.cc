#include "QGroundControlQmlGlobal.h"

#include "ADSBVehicleManager.h"
#include "AppSettings.h"
#include "AudioOutput.h"
#include "FirmwarePluginManager.h"
#include "GPSManager.h"
#include "LinkManager.h"
#include "LoggingCategoryModel.h"
#include "MAVLinkProtocol.h"
#include "MAVLinkSigningKeys.h"
#include "MultiVehicleManager.h"
#include "PositionManager.h"
#include "QGCCorePlugin.h"
#include "QGCFormat.h"
#include "QGCMapEngineManager.h"
#include "SettingsManager.h"
#ifndef QGC_NO_SERIAL_LINK
#include "SerialPortManager.h"
#endif
#ifdef QGC_ENABLE_MOCKLINK
#include "MockLink.h"
#endif

#include <QtCore/QLineF>
#include <QtCore/QSettings>
#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>

#include "QGCLoggingCategory.h"
#include "qgc_version.h"

QGC_LOGGING_CATEGORY(GuidedActionsControllerLog, "QMLControls.GuidedActionsController")

namespace {

QGroundControlQmlGlobal::ApplicationServices qmlServices;

}  // namespace

QGeoCoordinate QGroundControlQmlGlobal::_coord = QGeoCoordinate(0.0, 0.0);
double QGroundControlQmlGlobal::_zoom = 2;
double QGroundControlQmlGlobal::_heading = 0;

QGroundControlQmlGlobal::QGroundControlQmlGlobal(QObject* parent)
    : QObject(parent)
    , _mapEngineManager(QGCMapEngineManager::instance())
    , _adsbVehicleManager(ADSBVehicleManager::instance())
    , _missionCommandTree(qmlServices.missionCommandTree ? qmlServices.missionCommandTree() : nullptr)
    , _mavlinkSigningKeys(MAVLinkSigningKeys::instance())
    , _videoManager(qmlServices.videoManager ? qmlServices.videoManager() : nullptr)
    , _linkManager(LinkManager::instance())
    , _multiVehicleManager(MultiVehicleManager::instance())
    , _settingsManager(SettingsManager::instance())
    , _corePlugin(QGCCorePlugin::instance())
    , _globalPalette(new QGCPalette(this))
{
    // We clear the parent on this object since we run into shutdown problems caused by hybrid qml app. Instead we let it leak on shutdown.
    // setParent(nullptr);

    // Load last coordinates and zoom from config file
    QSettings settings;
    settings.beginGroup(_flightMapPositionSettingsGroup);
    _coord.setLatitude(settings.value(_flightMapPositionLatitudeSettingsKey, _coord.latitude()).toDouble());
    _coord.setLongitude(settings.value(_flightMapPositionLongitudeSettingsKey, _coord.longitude()).toDouble());
    _zoom = settings.value(_flightMapZoomSettingsKey, _zoom).toDouble();
    _heading = settings.value(_flightMapHeadingSettingsKey, _heading).toDouble();
    _flightMapPositionSettledTimer.setSingleShot(true);
    _flightMapPositionSettledTimer.setInterval(1000);
    (void) connect(&_flightMapPositionSettledTimer, &QTimer::timeout, this, []() {
        // When they settle, save flightMapPosition, Zoom and Heading to the config file
        QSettings settingsInner;
        settingsInner.beginGroup(_flightMapPositionSettingsGroup);
        settingsInner.setValue(_flightMapPositionLatitudeSettingsKey, _coord.latitude());
        settingsInner.setValue(_flightMapPositionLongitudeSettingsKey, _coord.longitude());
        settingsInner.setValue(_flightMapZoomSettingsKey, _zoom);
        settingsInner.setValue(_flightMapHeadingSettingsKey, _heading);
    });
    connect(this, &QGroundControlQmlGlobal::flightMapPositionChanged, this, [this](QGeoCoordinate) {
        if (!_flightMapPositionSettledTimer.isActive()) {
            _flightMapPositionSettledTimer.start();
        }
    });
    connect(this, &QGroundControlQmlGlobal::flightMapZoomChanged, this, [this](double) {
        if (!_flightMapPositionSettledTimer.isActive()) {
            _flightMapPositionSettledTimer.start();
        }
    });
    connect(this, &QGroundControlQmlGlobal::flightMapHeadingChanged, this, [this](double) {
        if (!_flightMapPositionSettledTimer.isActive()) {
            _flightMapPositionSettledTimer.start();
        }
    });
    if (qmlServices.connectVersionCheck) {
        qmlServices.connectVersionCheck(this);
    }
}

QGroundControlQmlGlobal::~QGroundControlQmlGlobal() {}

void QGroundControlQmlGlobal::setApplicationServices(const ApplicationServices& services)
{
    qmlServices = services;
}

GPSManager* QGroundControlQmlGlobal::gpsManager() const
{
    return GPSManager::instance();
}

PositionManager* QGroundControlQmlGlobal::positionManager() const
{
    return GPSManager::instance()->positionManager();
}

void QGroundControlQmlGlobal::saveGlobalSetting(const QString& key, const QString& value)
{
    QSettings settings;
    settings.beginGroup(kQmlGlobalKeyName);
    settings.setValue(key, value);
}

QString QGroundControlQmlGlobal::loadGlobalSetting(const QString& key, const QString& defaultValue)
{
    QSettings settings;
    settings.beginGroup(kQmlGlobalKeyName);
    return settings.value(key, defaultValue).toString();
}

void QGroundControlQmlGlobal::saveBoolGlobalSetting(const QString& key, bool value)
{
    QSettings settings;
    settings.beginGroup(kQmlGlobalKeyName);
    settings.setValue(key, value);
}

bool QGroundControlQmlGlobal::loadBoolGlobalSetting(const QString& key, bool defaultValue)
{
    QSettings settings;
    settings.beginGroup(kQmlGlobalKeyName);
    return settings.value(key, defaultValue).toBool();
}

#ifdef QGC_ENABLE_MOCKLINK
QGC_LOGGING_CATEGORY(QGroundControlQmlGlobalLog, "QMLControls.QGroundControlQmlGlobal")
#endif

void QGroundControlQmlGlobal::startMockLink(const QVariantMap& properties)
{
#ifdef QGC_ENABLE_MOCKLINK
    MockConfiguration* const mockConfig = new MockConfiguration(QStringLiteral("MockLink"));
    for (auto it = properties.cbegin(); it != properties.cend(); ++it) {
        if (!mockConfig->setProperty(it.key().toUtf8().constData(), it.value())) {
            qCWarning(QGroundControlQmlGlobalLog) << "Invalid MockConfiguration property:" << it.key() << it.value();
        }
    }
    (void) MockLink::startMockLink(mockConfig);
#else
    Q_UNUSED(properties);
#endif
}

QStringList QGroundControlQmlGlobal::mockLinkApmFirmwareVersions(int vehicleType) const
{
#ifdef QGC_ENABLE_MOCKLINK
    return MockLink::apmParamSetVersions(static_cast<MAV_TYPE>(vehicleType));
#else
    Q_UNUSED(vehicleType);
    return {};
#endif
}

void QGroundControlQmlGlobal::stopOneMockLink(void)
{
#ifdef QGC_ENABLE_MOCKLINK
    QList<SharedLinkInterfacePtr> sharedLinks = LinkManager::instance()->links();

    for (int i = 0; i < sharedLinks.count(); i++) {
        LinkInterface* link = sharedLinks[i].get();
        MockLink* mockLink = qobject_cast<MockLink*>(link);
        if (mockLink) {
            mockLink->disconnect();
            return;
        }
    }
#endif
}

bool QGroundControlQmlGlobal::singleFirmwareSupport(void)
{
    return FirmwarePluginManager::instance()->singleFirmwareSupport();
}

bool QGroundControlQmlGlobal::singleVehicleSupport(void)
{
    return FirmwarePluginManager::instance()->singleVehicleSupport();
}

bool QGroundControlQmlGlobal::px4ProFirmwareSupported()
{
    return FirmwarePluginManager::instance()->firmwareClassSupported(QGCMAVLink::FirmwareClassPX4);
}

bool QGroundControlQmlGlobal::apmFirmwareSupported()
{
    return FirmwarePluginManager::instance()->firmwareClassSupported(QGCMAVLink::FirmwareClassArduPilot);
}

bool QGroundControlQmlGlobal::betaflightFirmwareSupported()
{
    return FirmwarePluginManager::instance()->firmwareClassSupported(QGCMAVLink::FirmwareClassBetaflight);
}

QString QGroundControlQmlGlobal::bigSizeToString(quint64 size)
{
    return QGC::bigSizeToString(size);
}

bool QGroundControlQmlGlobal::linesIntersect(QPointF line1A, QPointF line1B, QPointF line2A, QPointF line2B)
{
    QPointF intersectPoint;

    auto intersect = QLineF(line1A, line1B).intersects(QLineF(line2A, line2B), &intersectPoint);

    return intersect == QLineF::BoundedIntersection && intersectPoint != line1A && intersectPoint != line1B;
}

void QGroundControlQmlGlobal::setFlightMapPosition(QGeoCoordinate& coordinate)
{
    if (coordinate != flightMapPosition()) {
        _coord.setLatitude(coordinate.latitude());
        _coord.setLongitude(coordinate.longitude());
        emit flightMapPositionChanged(coordinate);
    }
}

void QGroundControlQmlGlobal::setFlightMapZoom(double zoom)
{
    if (zoom != flightMapZoom()) {
        _zoom = zoom;
        emit flightMapZoomChanged(zoom);
    }
}

void QGroundControlQmlGlobal::setFlightMapHeading(double heading)
{
    if (heading != flightMapHeading()) {
        _heading = heading;
        emit flightMapHeadingChanged(heading);
    }
}

QString QGroundControlQmlGlobal::qgcVersion(void)
{
    QString versionStr = QCoreApplication::applicationVersion();
    if (QSysInfo::buildAbi().contains("32")) {
        versionStr += QStringLiteral(" %1").arg(tr("32 bit"));
    } else if (QSysInfo::buildAbi().contains("64")) {
        versionStr += QStringLiteral(" %1").arg(tr("64 bit"));
    }
    return versionStr;
}

QString QGroundControlQmlGlobal::qgcAppDate()
{
    return QGC_APP_DATE;
}

QString QGroundControlQmlGlobal::newStableVersion()
{
    return qmlServices.newStableVersion ? qmlServices.newStableVersion() : QString();
}

QString QGroundControlQmlGlobal::altitudeFrameExtraUnits(AltitudeFrame altFrame)
{
    switch (altFrame) {
    case AltitudeFrameNone:
        return QString();
    case AltitudeFrameRelative:
        return tr("Rel");
    case AltitudeFrameAbsolute:
        return tr("AMSL");
    case AltitudeFrameCalcAboveTerrain:
        return tr("AGLC");
    case AltitudeFrameTerrain:
        return tr("AGL");
    case AltitudeFrameMixed:
        return tr("Mixed");
    }

    // Should never get here but makes some compilers happy
    return QString();
}

QString QGroundControlQmlGlobal::altitudeFrameShortDescription(AltitudeFrame altFrame)
{
    switch (altFrame) {
    case AltitudeFrameNone:
        return QString();
    case AltitudeFrameRelative:
        return tr("Relative (%1)").arg(altitudeFrameExtraUnits(altFrame));
    case AltitudeFrameAbsolute:
        return tr("Absolute (%1)").arg(altitudeFrameExtraUnits(altFrame));
    case AltitudeFrameCalcAboveTerrain:
        return tr("Above Terrain Calculated (%1)").arg(altitudeFrameExtraUnits(altFrame));
    case AltitudeFrameTerrain:
        return tr("Above Terrain (%1)").arg(altitudeFrameExtraUnits(altFrame));
    case AltitudeFrameMixed:
        return tr("Mixed");
    }

    // Should never get here but makes some compilers happy
    return QString();
}

void QGroundControlQmlGlobal::showMessageDialog(QObject* owner, const QString& title, const QString& text, int buttons, QJSValue acceptFunction, QJSValue closeFunction)
{
    emit showMessageDialogRequested(owner, title, text, buttons, acceptFunction, closeFunction);
}

void QGroundControlQmlGlobal::testAudioOutput()
{
    AudioOutput::instance()->testAudioOutput();
}

void QGroundControlQmlGlobal::copyToClipboard(const QString& text)
{
    QGuiApplication::clipboard()->setText(text);
}

QString QGroundControlQmlGlobal::parameterFileExtension() const
{
    return AppSettings::parameterFileExtension;
}

QString QGroundControlQmlGlobal::telemetryFileExtension() const
{
    return AppSettings::telemetryFileExtension;
}

QString QGroundControlQmlGlobal::appName()
{
    return QCoreApplication::applicationName();
}

QObject* QGroundControlQmlGlobal::serialPortManager() const
{
#ifndef QGC_NO_SERIAL_LINK
    auto* manager = SerialPortManager::instance();
    (void) manager->availablePorts();
    return manager;
#else
    return nullptr;
#endif
}
