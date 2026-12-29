#include "GPSReceiverSettingsTest.h"

#include <limits>
#include <memory>
#include <optional>
#include <utility>

#include <QtCore/QCoreApplication>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QRegularExpression>
#include <QtCore/QScopeGuard>
#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>
#include <QtPositioning/QGeoCoordinate>
#include <QtQuick/QQuickItem>
#include <QtTest/QSignalSpy>

#include "AppSettings.h"
#include "Fact.h"
#include "GPSCorrectionManager.h"
#include "GPSFixedBaseEcef.h"
#include "GPSManager.h"
#include "GPSProtocolMath.h"
#include "GPSReceiver.h"
#include "GPSReceiverFactGroup.h"
#include "GPSReceiverRecorder.h"
#include "GPSSettingsBindings.h"
#include "GPSSiteAveraging.h"
#include "GPSSourceHealth.h"
#include "ManualScheduler.h"
#include "PositionManager.h"
#include "Qml/Support/GPSPanelFixtures.h"
#include "RTCM/Support/RTCMTestFrames.h"
#include "RTKSettings.h"
#include "Receiver/Support/GPSReceiverTestSupport.h"
#include "Receiver/Support/ScriptedReceiverWorker.h"
#include "SettingsManager.h"
#include "Support/GPSQmlTestHelpers.h"
#include "Support/GPSTestHelpers.h"
#include "Support/RTKTestSites.h"
#include "UnitsSettings.h"

using namespace GPSTest;

namespace {

enum class SurveyChange
{
    Repeat,
    Restart,
    Reconnect,
};

std::unique_ptr<QObject> createReceiverStatus(GPSTest::QmlEngine& engine, GPSReceiver* receiver = nullptr, int width = 0)
{
    QVariantMap properties;
    if (receiver) {
        properties.insert(QStringLiteral("receiver"), QVariant::fromValue(receiver));
    }
    if (width > 0) {
        properties.insert(QStringLiteral("width"), width);
    }
    return engine.create(GPSTest::sourceQmlUrl(QStringLiteral("GPS/Qml/Receiver/GPSReceiverStatus.qml")), properties);
}

/// A receiver session that follows the settings; scripted workers stand in for the receiver hardware.
struct SettingsReceiver
{
    explicit SettingsReceiver(RTKSettings* settings) { GPSSettingsBindings::bindReceiver(settings, &gps); }

    ScriptedReceiverWorker* worker() const { return workers.current(); }

#ifndef QGC_NO_SERIAL_LINK
    // Every device the tests select; the panel's own port list decides which ones it shows as available.
    TestSerialPorts serial{{serialPort(QStringLiteral("/test/receiver")), serialPort(QStringLiteral("/test/other")), serialPort(QStringLiteral("/test/missing"))}};
    GPSTest::ScriptedGPSReceiver scripted{nullptr, {.serialPorts = &serial.manager}};
#else
    GPSTest::ScriptedGPSReceiver scripted;
#endif
    GPSReceiver& gps = scripted.receiver;
    ScriptedReceiverWorkerFactory& workers = scripted.workers;
};

/// A serial device picker entry, labelled with its path unless @a label is given.
QVariant portEntries(const QString& path, const QString& label = {})
{
    return QVariant::fromValue(QList<GPSSerialPortEntry>{{.value = path, .label = label.isEmpty() ? path : label}});
}

/// The receiver settings panel over saved settings for a manufacturer, and a scripted receiver that follows them.
struct Panel
{
    explicit Panel(int manufacturer)
        : settings(manufacturer)
        , receiver(settings.settings)
    {}

    /// Creates the panel; false on failure, with the reason in the engine's lastError().
    [[nodiscard]] bool create()
    {
        item = engine.create(
            GPSTest::sourceQmlUrl(QStringLiteral("GPS/Qml/Receiver/GPSReceiverSettings.qml")),
            {{QStringLiteral("receiver"), QVariant::fromValue(&receiver.gps)},
             {QStringLiteral("settings"), QVariant::fromValue(settings.settings)},
             {QStringLiteral("autoConnectFact"), QVariant::fromValue(settings.autoConnect)},
             {QStringLiteral("serialPorts"), portEntries(QStringLiteral("/test/receiver"))},
             {QStringLiteral("serialBaudRates"), QVariant::fromValue(QList<int>{115200, 230400})}});
        return item != nullptr;
    }

    template <typename T = QQuickItem>
    T* find(const char* name) const
    {
        return item->findChild<T*>(QString::fromLatin1(name));
    }

    RTKSettingsFixture settings;
    SettingsReceiver receiver;
    GPSTest::QmlEngine engine;
    std::unique_ptr<QObject> item;
};

struct BaseSiteControls
{
    const Panel& panel;
    QQuickItem* picker = panel.find("rtkBaseSitePicker");
    QQuickItem* preview = panel.find("rtkBaseSitePreview");
    QQuickItem* match = panel.find("rtkBaseSiteMatch");
    QQuickItem* use = panel.find("rtkBaseSiteUse");
    QQuickItem* remove = panel.find("rtkBaseSiteDelete");
    QQuickItem* name = panel.find("rtkBaseSiteName");
    QQuickItem* save = panel.find("rtkBaseSiteSave");
    QQuickItem* failed = panel.find("rtkBaseSiteSaveFailed");

    bool complete() const { return picker && preview && match && use && remove && name && save && failed; }
};

}  // namespace

void GPSReceiverSettingsTest::_surveySaveWorkflow()
{
    // How each family maps the saved base settings is GPSSettingsBindingsTest's; this is the panel's workflow.
    Panel panel(gpsReceiverManufacturerForType(GPSType::ublox));
    QVERIFY2(panel.create(), qPrintable(panel.engine.lastError()));
    auto* connect = panel.find("rtkConnectButton");
    auto* fixed = panel.find("rtkFixedMode");
    auto* manufacturerControl = panel.find("rtkManufacturer");
    QVERIFY(connect && fixed && manufacturerControl);
    ScriptedReceiverWorkerFactory& workers = panel.receiver.workers;
    QVERIFY(QMetaObject::invokeMethod(connect, "click"));
    QVERIFY(panel.receiver.gps.hasReceiver());
    QCOMPARE(workers.count(), 1);
    QVERIFY(!fixed->isEnabled());
    QVERIFY(!manufacturerControl->isEnabled());

    // The application's receiver completes a survey; GPSManager keeps its position for a fixed-position start.
    RTKSettings* const settings = panel.settings.settings;
    AppReceiver base;
    QVERIFY(base.connect());
    base.survey(0.75);
    QVERIFY(GPSManager::instance()->saveCurrentBasePosition());
    QCOMPARE(settings->fixedBasePositionLatitude()->rawValue().toDouble(), kSurveyedPosition.latitudeDegrees);
    QCOMPARE(settings->fixedBasePositionLongitude()->rawValue().toDouble(), kSurveyedPosition.longitudeDegrees);
    QCOMPARE(settings->fixedBasePositionAltitude()->rawValue().toDouble(), kSurveyedPosition.altitudeMeters);
    QCOMPARE(settings->fixedBasePositionAccuracy()->rawValue().toDouble(), 0.75);
    QCOMPARE(settings->useFixedBasePosition()->rawValue().toInt(), 0);

    QVERIFY(QMetaObject::invokeMethod(connect, "click"));
    QVERIFY(!panel.receiver.gps.hasReceiver());
    workers.finishRetired();
    QVERIFY(fixed->isEnabled());
    QVERIFY(QMetaObject::invokeMethod(fixed, "click"));
    QCOMPARE(settings->useFixedBasePosition()->rawValue().toInt(), 1);
    QVERIFY(QMetaObject::invokeMethod(connect, "click"));
    QCOMPARE(workers.count(), 2);
    // The saved position starts the fixed base.
    const GPSBaseStationConfig::Mode savedPosition = GPSBaseStationConfig::Fixed{.position = kSurveyedPosition, .accuracyMeters = 0.75f};
    QVERIFY(workers.current()->capturedConfig().base.mode == savedPosition);
}

void GPSReceiverSettingsTest::_surveySavedAsSite()
{
    RTKSettingsFixture settings(gpsReceiverManufacturerForType(GPSType::ublox));
    RTKSettings* const rtk = settings.settings;
    AppReceiver base;
    QVERIFY(base.connect());
    GPSTest::QmlEngine engine;
    auto status = createReceiverStatus(engine);
    QVERIFY2(status, qPrintable(engine.lastError()));
    auto* name = status->findChild<QObject*>(QStringLiteral("rtkSurveySiteName"));
    auto* save = status->findChild<QObject*>(QStringLiteral("rtkSurveySaveButton"));
    auto* failed = status->findChild<QObject*>(QStringLiteral("rtkSurveySiteNotice"));
    QVERIFY(name && save && failed);
    QCOMPARE(name->property("maximumLength").toInt(), static_cast<int>(RTKSettings::MaxBaseSiteNameLength));
    QVERIFY(!name->property("visible").toBool());
    base.survey(0.75);
    QVERIFY(name->property("visible").toBool());
    QVERIFY(!failed->property("visible").toBool());

    // A full list cannot keep another site: nothing is saved, and the panel says why.
    QVERIFY(fillBaseSites(*rtk));
    const QString site = QStringLiteral("North field");
    QVERIFY(name->setProperty("text", QStringLiteral(" North field ")));
    QVERIFY(!save->property("enabled").toBool());
    QVERIFY(!GPSManager::instance()->saveCurrentBasePosition(site));
    QVERIFY(failed->property("visible").toBool());
    QVERIFY(save->property("visible").toBool());
    QVERIFY(!base.facts()->currentBasePositionSaved());
    QCOMPARE(rtk->fixedBasePositionLatitude()->rawValue().toDouble(), 0.0);
    QVERIFY(!rtk->baseSiteNames().contains(site));

    // With room for it, the survey becomes the fixed base position and a site of that name.
    QVERIFY(rtk->removeBaseSite(QStringLiteral("Site 0")));
    QVERIFY(save->property("enabled").toBool());
    QVERIFY(!failed->property("visible").toBool());
    QVERIFY(QMetaObject::invokeMethod(save, "click"));
    QVERIFY(!save->property("visible").toBool());
    QCOMPARE(rtk->fixedBasePositionLatitude()->rawValue().toDouble(), kSurveyedPosition.latitudeDegrees);
    QCOMPARE(rtk->baseSites().last(), sampleBaseSite(site));
}

void GPSReceiverSettingsTest::_replaceSiteFromSurvey()
{
    RTKSettingsFixture settings(gpsReceiverManufacturerForType(GPSType::ublox));
    const RTKBaseSite site{.name = QStringLiteral("North"), .latitude = 47.5, .longitude = 8.25};
    QVERIFY(settings.settings->saveBaseSite(site));
    AppReceiver base;
    QVERIFY(base.connect());
    GPSTest::QmlWindowFixture window;
    GPSTest::QmlEngine engine;
    GPSTest::MessageDialog dialog;
    auto status = createReceiverStatus(engine);
    QVERIFY2(status, qPrintable(engine.lastError()));
    auto* panel = qobject_cast<QQuickItem*>(status.get());
    QVERIFY(panel);
    panel->setParentItem(window.contentItem());
    auto* name = status->findChild<QQuickItem*>(QStringLiteral("rtkSurveySiteName"));
    auto* save = status->findChild<QQuickItem*>(QStringLiteral("rtkSurveySaveButton"));
    QVERIFY(name && save);
    base.survey(0.75);
    QVERIFY(name->setProperty("text", QStringLiteral(" North ")));
    QCOMPARE(save->property("text").toString(), QStringLiteral("Replace Site"));
    QVERIFY(QMetaObject::invokeMethod(save, "click"));
    QVERIFY(dialog.text().contains(QStringLiteral("“North”")));
    QCOMPARE(settings.settings->baseSites().first(), site);
    QCOMPARE(settings.settings->fixedBasePosition().latitude, 0.);
    QVERIFY(!base.facts()->currentBasePositionSaved());

    // Accepting for a panel that was closed meanwhile saves nothing.
    panel->setVisible(false);
    QVERIFY(dialog.accept());
    QVERIFY(!dialog.open());
    panel->setVisible(true);
    QVERIFY(name->property("text").toString().isEmpty());
    QVERIFY(name->setProperty("text", site.name));
    QVERIFY(QMetaObject::invokeMethod(save, "click"));

    // A result that changed while the dialog was open asks again.
    base.survey(0.5);
    QVERIFY(dialog.accept());
    QVERIFY(dialog.open());
    auto moved = kSurveyedPosition;
    moved.longitudeDegrees += 0.001;
    base.survey(0.5, false, moved);
    QVERIFY(dialog.accept());
    QVERIFY(dialog.open());
    // A new survey or a new connection clears the name, so nothing is left to replace.
    base.survey(0.5, true);
    base.survey(0.5);
    QVERIFY(name->property("text").toString().isEmpty());
    QVERIFY(dialog.accept());
    QVERIFY(!dialog.open());
    QVERIFY(name->setProperty("text", site.name));
    QVERIFY(QMetaObject::invokeMethod(save, "click"));
    base.disconnect();
    QVERIFY(base.connect());
    base.survey(0.5);
    QVERIFY(save->isVisible() && save->isEnabled());
    QVERIFY(name->property("text").toString().isEmpty());
    QVERIFY(dialog.accept());
    QVERIFY(!dialog.open());
    QCOMPARE(settings.settings->baseSites().first(), site);

    // Repeating the same result keeps the question valid.
    QVERIFY(name->setProperty("text", site.name));
    QVERIFY(QMetaObject::invokeMethod(save, "click"));
    base.survey(0.5);
    QVERIFY(dialog.accept());
    QVERIFY(!dialog.open());
    QVERIFY(!base.facts()->basePositionSaveFailed());
    QVERIFY(base.facts()->currentBasePositionSaved());
    QCOMPARE(settings.settings->baseSites().first().latitude, kSurveyedPosition.latitudeDegrees);
    QCOMPARE(settings.settings->fixedBasePosition().accuracy, 0.5);
}

void GPSReceiverSettingsTest::_namedSurveyRollback()
{
    RTKSettingsFixture settings(gpsReceiverManufacturerForType(GPSType::ublox));
    auto* const rtk = settings.settings;
    const RTKBaseSite original{.name = QStringLiteral("North"), .latitude = 47.5, .longitude = 8.25, .altitude = 420., .accuracy = 1.5};
    QVERIFY(rtk->setFixedBasePosition(original));
    const auto position = rtk->fixedBasePosition();
    const auto stored = rtk->savedBaseSites()->rawValue();
    AppReceiver base;
    QVERIFY(base.connect());
    base.survey(0.75);
    GPSTest::QmlEngine engine;
    GPSTest::MessageDialog dialog;
    auto status = createReceiverStatus(engine);
    QVERIFY2(status, qPrintable(engine.lastError()));
    auto* name = status->findChild<QQuickItem*>(QStringLiteral("rtkSurveySiteName"));
    auto* save = status->findChild<QQuickItem*>(QStringLiteral("rtkSurveySaveButton"));
    QVERIFY(name && save);
    QVERIFY(name->setProperty("text", original.name));
    QVERIFY(QMetaObject::invokeMethod(save, "click"));
    QVERIFY(dialog.open());

    // The site is written last, after all four position Facts have changed.
    QObject observer;
    connect(rtk->savedBaseSites(), &Fact::rawValueChanged, &observer, [rtk] { rtk->savedBaseSites()->setRawValue(QString()); }, Qt::SingleShotConnection);
    QVERIFY(dialog.accept());
    QVERIFY(base.facts()->basePositionSaveFailed());
    QVERIFY(!base.facts()->currentBasePositionSaved());
    QCOMPARE(rtk->fixedBasePosition(), position);
    QCOMPARE(rtk->savedBaseSites()->rawValue(), stored);
    QCOMPARE(rtk->baseSites(), QList<RTKBaseSite>{original});

    QVERIFY(QMetaObject::invokeMethod(save, "click"));
    QCOMPARE(rtk->baseSites().first(), original);
    QVERIFY(dialog.accept());
    QVERIFY(!base.facts()->basePositionSaveFailed());
    QVERIFY(base.facts()->currentBasePositionSaved());
    QCOMPARE(rtk->baseSites().first(), sampleBaseSite(original.name));
    QCOMPARE(rtk->fixedBasePosition(), sampleBaseSite({}));
}

void GPSReceiverSettingsTest::_baseSitePicker()
{
    Panel panel(gpsReceiverManufacturerForType(GPSType::ublox));
    RTKSettings* const settings = panel.settings.settings;
    settings->useFixedBasePosition()->setRawValue(static_cast<int>(BaseModeDefinition::Mode::BaseFixed));
    QVERIFY(settings->setFixedBasePosition({.name = {}, .latitude = 47.5, .longitude = 8.25, .altitude = 512.5, .accuracy = 0.75}));
    QVERIFY2(panel.create(), qPrintable(panel.engine.lastError()));
    const BaseSiteControls sites{panel};
    GPSTest::MessageDialog dialog;
    QVERIFY(sites.complete());
    // Without a saved site there is nothing to pick, and a site needs a name, which the settings limit.
    QVERIFY(!sites.picker->isVisible());
    QVERIFY(sites.name->isVisible());
    QVERIFY(!sites.save->isEnabled());
    QCOMPARE(sites.name->property("maximumLength").toInt(), static_cast<int>(RTKSettings::MaxBaseSiteNameLength));

    const QString north = QStringLiteral("North field");
    const QString south = QStringLiteral("South field");
    QVERIFY(sites.name->setProperty("text", north));
    QVERIFY(QMetaObject::invokeMethod(sites.save, "click"));
    settings->fixedBasePositionLatitude()->setRawValue(-33.5);
    QVERIFY(sites.name->setProperty("text", south));
    QVERIFY(QMetaObject::invokeMethod(sites.save, "click"));
    QCOMPARE(settings->baseSiteNames(), (QStringList{north, south}));
    // The picker shows the site just saved, not the first one a new list selects.
    QVERIFY(sites.picker->isVisible());
    QCOMPARE(sites.picker->property("currentText").toString(), south);

    // Picking a site changes nothing until it is used, which makes it the fixed base position the receiver starts from.
    QVERIFY(sites.picker->setProperty("currentIndex", 0));
    QCOMPARE(settings->fixedBasePositionLatitude()->rawValue().toDouble(), -33.5);
    QVERIFY(QMetaObject::invokeMethod(sites.use, "click"));
    QCOMPARE(settings->fixedBasePositionLatitude()->rawValue().toDouble(), 47.5);
    QVERIFY(panel.receiver.gps.connectReceiver());
    const GPSBaseStationConfig::Mode northPosition =
        GPSBaseStationConfig::Fixed{.position = {.latitudeDegrees = 47.5, .longitudeDegrees = 8.25, .altitudeMeters = 512.5}, .accuracyMeters = 0.75f};
    QVERIFY(panel.receiver.worker()->capturedConfig().base.mode == northPosition);
    // A connected receiver keeps its position, which can still be saved as a site.
    QVERIFY(!sites.use->isEnabled());
    QVERIFY(sites.picker->setProperty("currentIndex", 1));
    QVERIFY(QMetaObject::invokeMethod(sites.use, "click"));
    QCOMPARE(settings->fixedBasePositionLatitude()->rawValue().toDouble(), 47.5);
    QVERIFY(sites.name->property("text").toString().isEmpty());
    QVERIFY(sites.name->setProperty("text", north));
    QCOMPARE(sites.save->property("text").toString(), QStringLiteral("Replace Site"));
    QVERIFY(sites.save->isEnabled() && sites.remove->isEnabled());
    panel.receiver.gps.disconnectReceiver();

    // A full list refuses another name and says so until there is room.
    QVERIFY(fillBaseSites(*settings));
    QVERIFY(sites.name->setProperty("text", QStringLiteral("One too many")));
    QVERIFY(!sites.save->isEnabled());
    QVERIFY(sites.failed->isVisible());
    QCOMPARE(settings->baseSites().size(), RTKSettings::MaxBaseSites);
    QVERIFY(sites.picker->setProperty("currentIndex", 1));
    QVERIFY(QMetaObject::invokeMethod(sites.remove, "click"));
    QVERIFY(dialog.text().contains(south));
    QVERIFY(settings->baseSiteNames().contains(south));
    // The dialog deletes the site it named, whatever is picked since.
    QVERIFY(sites.picker->setProperty("currentIndex", 0));
    QVERIFY(dialog.accept());
    QVERIFY(!sites.failed->isVisible());
    QVERIFY(!settings->baseSiteNames().contains(south));
    QCOMPARE(settings->baseSiteNames().first(), north);
}

void GPSReceiverSettingsTest::_baseSiteSelectionOnOpen()
{
    Panel panel(gpsReceiverManufacturerForType(GPSType::ublox));
    auto* const settings = panel.settings.settings;
    auto* const mode = settings->useFixedBasePosition();
    mode->setRawValue(static_cast<int>(BaseModeDefinition::Mode::BaseFixed));
    const auto first = sampleBaseSite();
    QVERIFY(settings->saveBaseSite(first));
    auto survey = sampleBaseSite(QStringLiteral("Survey"));
    survey.accuracy = 0.022;
    QVERIFY(settings->setFixedBasePosition(survey));
    QVERIFY(settings->saveFixedBasePositionAsSite(QStringLiteral("Same position")));

    // The first match wins even when the accuracy Fact rounded the saved survey value.
    const QSignalSpy changed(settings, &RTKSettings::fixedBasePositionChanged);
    QVERIFY2(panel.create(), qPrintable(panel.engine.lastError()));
    const BaseSiteControls sites{panel};
    QVERIFY(sites.complete());
    QCOMPARE(sites.picker->property("currentText").toString(), survey.name);
    QVERIFY(!sites.use->isEnabled());
    QVERIFY(changed.isEmpty());

    // Editing the position leaves the operator's preview alone until the picker reopens.
    QVERIFY(sites.picker->setProperty("currentIndex", 2));
    settings->fixedBasePositionLatitude()->setRawValue(42.);
    QCOMPARE(sites.picker->property("currentIndex").toInt(), 2);
    QVERIFY(sites.use->isEnabled());
    mode->setRawValue(static_cast<int>(BaseModeDefinition::Mode::BaseSurveyIn));
    mode->setRawValue(static_cast<int>(BaseModeDefinition::Mode::BaseFixed));
    QCOMPARE(sites.picker->property("currentText").toString(), first.name);
    QCOMPARE(settings->fixedBasePosition().latitude, 42.);
    QVERIFY(sites.use->isEnabled());

    mode->setRawValue(static_cast<int>(BaseModeDefinition::Mode::BaseSurveyIn));
    survey.name = QStringLiteral("New survey");
    survey.latitude = 43.;
    QVERIFY(settings->setFixedBasePosition(survey));
    mode->setRawValue(static_cast<int>(BaseModeDefinition::Mode::BaseFixed));
    QCOMPARE(sites.picker->property("currentText").toString(), survey.name);
    QVERIFY(!sites.use->isEnabled());
}

void GPSReceiverSettingsTest::_baseSiteSelectionAcrossPanels()
{
    Panel panel(gpsReceiverManufacturerForType(GPSType::ublox));
    Panel other(gpsReceiverManufacturerForType(GPSType::ublox));
    auto* const settings = panel.settings.settings;
    settings->useFixedBasePosition()->setRawValue(static_cast<int>(BaseModeDefinition::Mode::BaseFixed));
    const auto chosen = sampleBaseSite(QStringLiteral("South"));
    QVERIFY(settings->saveBaseSite({.name = QStringLiteral("North"), .latitude = 42.}));
    QVERIFY(settings->saveBaseSite({.name = QStringLiteral("East"), .latitude = 43.}));
    QVERIFY(settings->saveBaseSite(chosen));
    QVERIFY2(panel.create(), qPrintable(panel.engine.lastError()));
    QVERIFY2(other.create(), qPrintable(other.engine.lastError()));
    const BaseSiteControls sites{panel};
    const BaseSiteControls editor{other};
    GPSTest::MessageDialog dialog;
    QVERIFY(sites.complete() && editor.complete());
    QVERIFY(sites.picker->setProperty("currentIndex", 2));

    // Only the panel saving a site switches to the new name.
    const QString west = QStringLiteral("West");
    QVERIFY(editor.name->setProperty("text", west));
    QVERIFY(QMetaObject::invokeMethod(editor.save, "click"));
    QCOMPARE(editor.picker->property("currentText").toString(), west);
    QCOMPARE(sites.picker->property("currentText").toString(), chosen.name);

    // Removing an earlier entry moves the selected site to another index.
    QVERIFY(editor.picker->setProperty("currentIndex", 0));
    QVERIFY(QMetaObject::invokeMethod(editor.remove, "click"));
    QVERIFY(dialog.accept());
    QCOMPARE(sites.picker->property("currentIndex").toInt(), 1);
    QCOMPARE(sites.picker->property("currentText").toString(), chosen.name);
    QVERIFY(sites.preview->property("text").toString().contains(QStringLiteral("47.123456789")));
    QCOMPARE(settings->fixedBasePosition().latitude, 0.);
    QVERIFY(QMetaObject::invokeMethod(sites.use, "click"));
    QVERIFY(settings->fixedBasePosition().matchesPosition(chosen));

    QVERIFY(settings->removeBaseSite(chosen.name));
    QCOMPARE(sites.picker->property("currentText").toString(), QStringLiteral("East"));
    QVERIFY(settings->fixedBasePosition().matchesPosition(chosen));
}

void GPSReceiverSettingsTest::_fixedBaseEcef()
{
    Panel panel(gpsReceiverManufacturerForType(GPSType::ublox));
    auto* const settings = panel.settings.settings;
    settings->useFixedBasePosition()->setRawValue(static_cast<int>(BaseModeDefinition::Mode::BaseFixed));
    settings->fixedBaseAntennaHeight()->setRawValue(1.25);
    QVERIFY2(panel.create(), qPrintable(panel.engine.lastError()));
    auto* const ecef = panel.item->findChild<GPSFixedBaseEcef*>();
    auto* const latitude = panel.find("rtkFixedBaseLatitude");
    auto* const x = panel.find("rtkFixedBaseEcefX");
    auto* const apply = panel.find("rtkEcefApply");
    auto* const reset = panel.find("rtkEcefReset");
    auto* const preview = panel.find("rtkEcefPreview");
    auto* const notice = panel.find("rtkEcefNotice");
    auto* const connectButton = panel.find("rtkConnectButton");
    const BaseSiteControls sites{panel};
    QVERIFY(ecef && latitude && x && apply && reset && preview && notice && connectButton && sites.complete());
    QVERIFY(latitude->isVisible() && !x->isVisible());
    settings->fixedBasePositionFormat()->setRawValue(RTKSettings::Ecef);
    QVERIFY(!latitude->isVisible() && x->isVisible());
    QCOMPARE(ecef->x()->rawValue().toDouble(), 6378137.);
    const auto original = settings->fixedBasePosition();
    ecef->x()->setRawValue(0.);
    QVERIFY(!apply->isEnabled() && !sites.save->isEnabled() && !connectButton->isEnabled());
    QVERIFY(!preview->isVisible() && notice->property("warning").toBool());
    QVERIFY(!ecef->apply());
    QVERIFY(ecef->dirty());
    QCOMPARE(settings->fixedBasePosition(), original);
    QVERIFY(QMetaObject::invokeMethod(reset, "click"));
    QVERIFY(!ecef->dirty());
    QCOMPARE(ecef->x()->rawValue().toDouble(), 6378137.);

    const auto xyz = GPSProtocolMath::toEcef({-33.5, 148.25, 123.75});
    ecef->x()->setRawValue(xyz.x);
    ecef->y()->setRawValue(xyz.y);
    ecef->z()->setRawValue(xyz.z);
    QCOMPARE(settings->fixedBasePosition(), original);
    QVERIFY(preview->isVisible() && apply->isEnabled() && !connectButton->isEnabled());
    const QString text = preview->property("text").toString();
    QVERIFY(text.contains(QStringLiteral("-33.500000000")) && text.contains(QStringLiteral("148.250000000")));
    QVERIFY(qAbs(ecef->preview().antennaAltitude() - 125.) < 1e-8);
    QVERIFY(QMetaObject::invokeMethod(apply, "click"));
    QVERIFY(!preview->isVisible() && preview->property("text").toString().isEmpty());
    QVERIFY(!ecef->dirty());
    const auto applied = settings->fixedBasePosition();
    QCOMPARE(applied.latitude, -33.5);
    QCOMPARE(applied.longitude, 148.25);
    QVERIFY(qAbs(applied.altitude - 123.75) < 1e-8);
    QCOMPARE(applied.antennaHeight, 1.25);
    settings->fixedBasePositionFormat()->setRawValue(RTKSettings::Geodetic);
    QCOMPARE(settings->fixedBasePosition(), applied);
    QVERIFY(settings->setFixedBasePosition(original));
    QCOMPARE(ecef->x()->rawValue().toDouble(), 6378137.);
    QCOMPARE(ecef->z()->rawValue().toDouble(), 0.);
}

void GPSReceiverSettingsTest::_typingEcef()
{
    GPSTest::QmlWindowFixture window;
    Panel panel(gpsReceiverManufacturerForType(GPSType::ublox));
    auto* settings = panel.settings.settings;
    settings->useFixedBasePosition()->setRawValue(static_cast<int>(BaseModeDefinition::Mode::BaseFixed));
    settings->fixedBasePositionFormat()->setRawValue(RTKSettings::Ecef);
    QVERIFY2(panel.create(), qPrintable(panel.engine.lastError()));
    QVERIFY(window.showActive(qobject_cast<QQuickItem*>(panel.item.get())));
    auto* input = panel.find("rtkFixedBaseEcefXInput");
    auto* apply = panel.find("rtkEcefApply");
    auto* reset = panel.find("rtkEcefReset");
    auto* preview = panel.find("rtkEcefPreview");
    auto* connectButton = panel.find("rtkConnectButton");
    QVERIFY(input && apply && reset && preview && connectButton);
    input->forceActiveFocus();
    QVERIFY(input->hasActiveFocus());
    QVERIFY(QMetaObject::invokeMethod(input, "selectAll"));
    for (const char key : QByteArrayLiteral("6378138.5")) {
        QTest::keyClick(window.window(), key);
    }
    QCOMPARE(input->property("text").toString(), QStringLiteral("6378138.5"));
    QVERIFY(input->hasActiveFocus() && preview->isVisible() && apply->isEnabled());
    QCOMPARE(settings->fixedBasePosition().altitude, 0.);
    QTest::keyClick(window.window(), Qt::Key_Period);
    QVERIFY(!preview->isVisible() && !apply->isEnabled() && !connectButton->isEnabled());
    QTest::keyClick(window.window(), Qt::Key_Backspace);
    QVERIFY(preview->isVisible() && apply->isEnabled());
    QVERIFY(QMetaObject::invokeMethod(apply, "click"));
    QVERIFY(qAbs(settings->fixedBasePosition().altitude - 1.5) < 1e-8);

    input->forceActiveFocus();
    QVERIFY(QMetaObject::invokeMethod(input, "selectAll"));
    QTest::keyClick(window.window(), Qt::Key_Minus);
    QVERIFY(!apply->isEnabled() && reset->isEnabled());
    QVERIFY(QMetaObject::invokeMethod(reset, "click"));
    QCOMPARE(input->property("text").toString(), QStringLiteral("6378138.500000"));
    QVERIFY(!reset->isEnabled());
}

void GPSReceiverSettingsTest::_pasteEcef_data()
{
    QTest::addColumn<QString>("text");
    QTest::addColumn<bool>("accepted");
    QTest::newRow("csv") << QStringLiteral("  -6379462.123456, 0, 0\r\n") << true;
    QTest::newRow("spreadsheet") << QStringLiteral("-6379462.123456\t0\t0") << true;
    QTest::newRow("lines") << QStringLiteral("-6379462.123456\n0\n0") << true;
    QTest::newRow("missing") << QStringLiteral("6378137, , 0") << false;
    QTest::newRow("extra") << QStringLiteral("6378137,0,0,1") << false;
    QTest::newRow("invalid") << QStringLiteral("6378137 none 0") << false;
    QTest::newRow("infinite") << QStringLiteral("6378137 inf 0") << false;
    QTest::newRow("not-ecef") << QStringLiteral("47.5, 8.25, 512.5") << false;
    QTest::newRow("oversized") << QString(300, QLatin1Char(' ')) + QStringLiteral("6378137 0 0") << false;
}

void GPSReceiverSettingsTest::_pasteEcef()
{
    QFETCH(QString, text);
    QFETCH(bool, accepted);
    RTKSettings settings;
    auto original = sampleBaseSite({});
    original.antennaHeight = 1.25;
    QVERIFY(settings.setFixedBasePosition(original));
    GPSFixedBaseEcef editor;
    editor.setSettings(&settings);
    editor.x()->setRawValue(editor.x()->rawValue().toDouble() + 1.);
    const auto previous = editor.preview();
    QSignalSpy changes(&editor, &GPSFixedBaseEcef::previewChanged);
    QCOMPARE(editor.stageCoordinates(text), accepted);
    QCOMPARE(changes.count(), accepted ? 1 : 0);
    QCOMPARE(settings.fixedBasePosition(), original);
    QVERIFY(editor.dirty());
    if (!accepted) {
        QCOMPARE(editor.preview(), previous);
        return;
    }
    QCOMPARE(editor.x()->rawValue().toDouble(), -6379462.123456);
    QCOMPARE(editor.y()->rawValue().toDouble(), 0.);
    QCOMPARE(editor.z()->rawValue().toDouble(), 0.);
    QVERIFY(editor.apply());
    const auto applied = settings.fixedBasePosition();
    QVERIFY(qAbs(applied.altitude - 1325.123456) < 1e-8);
    QCOMPARE(applied.antennaHeight, original.antennaHeight);
    QCOMPARE(applied.accuracy, original.accuracy);
}

void GPSReceiverSettingsTest::_ecefPreview_data()
{
    QTest::addColumn<GPSEllipsoidPosition>("position");
    QTest::addColumn<bool>("warning");
    QTest::newRow("north-pole") << GPSEllipsoidPosition{90., 0., 50.} << false;
    QTest::newRow("near-south-pole") << GPSEllipsoidPosition{-89.99999, 45., 120.} << false;
    QTest::newRow("antimeridian") << GPSEllipsoidPosition{0., 180., -30.} << false;
    QTest::newRow("west-antimeridian") << GPSEllipsoidPosition{35., -179.999999, 25.} << false;
    QTest::newRow("lower-limit") << GPSEllipsoidPosition{0., 0., -1000.} << false;
    QTest::newRow("too-low") << GPSEllipsoidPosition{0., 0., -1001.} << true;
    QTest::newRow("upper-limit-with-offset") << GPSEllipsoidPosition{0., 0., 9999.} << false;
    QTest::newRow("too-high-with-offset") << GPSEllipsoidPosition{0., 0., 10000.} << true;
    QTest::newRow("submillimeter-height") << GPSEllipsoidPosition{45., 12., 1325.123456} << false;
}

void GPSReceiverSettingsTest::_ecefPreview()
{
    QFETCH(GPSEllipsoidPosition, position);
    QFETCH(bool, warning);
    Panel panel(gpsReceiverManufacturerForType(GPSType::ublox));
    auto* settings = panel.settings.settings;
    settings->useFixedBasePosition()->setRawValue(static_cast<int>(BaseModeDefinition::Mode::BaseFixed));
    settings->fixedBasePositionFormat()->setRawValue(RTKSettings::Ecef);
    settings->fixedBaseAntennaHeight()->setRawValue(1.);
    QVERIFY2(panel.create(), qPrintable(panel.engine.lastError()));
    auto* editor = panel.item->findChild<GPSFixedBaseEcef*>();
    auto* preview = panel.find("rtkEcefPreview");
    auto* effective = panel.find("rtkAntennaAltitude");
    QVERIFY(editor && preview && effective);
    const auto xyz = GPSProtocolMath::toEcef(position);
    editor->x()->setRawValue(xyz.x);
    editor->y()->setRawValue(xyz.y);
    editor->z()->setRawValue(xyz.z);
    QVERIFY(preview->isVisible() && !effective->isVisible());
    QCOMPARE(preview->property("warning").toBool(), warning);
    const auto site = editor->preview();
    QVERIFY(qAbs(site.latitude - position.latitudeDegrees) < 1e-8);
    QVERIFY(qAbs(site.longitude - position.longitudeDegrees) < 1e-8);
    QVERIFY(qAbs(site.altitude - position.altitudeMeters) < 1e-8);
    QCOMPARE(site.antennaAltitude(), site.altitude + 1.);
    QVERIFY(editor->apply());
    QCOMPARE(settings->fixedBasePosition(), site);
    QVERIFY(effective->isVisible());
    QCOMPARE(effective->property("warning").toBool(), warning);
}

void GPSReceiverSettingsTest::_baseSitePreviewAndReplacement()
{
    Panel panel(gpsReceiverManufacturerForType(GPSType::ublox));
    RTKSettings* const settings = panel.settings.settings;
    auto* const units = SettingsManager::instance()->unitsSettings();
    units->horizontalDistanceUnits()->setRawValue(UnitsSettings::HorizontalDistanceUnitsMeters);
    units->verticalDistanceUnits()->setRawValue(UnitsSettings::VerticalDistanceUnitsFeet);
    settings->useFixedBasePosition()->setRawValue(static_cast<int>(BaseModeDefinition::Mode::BaseFixed));
    RTKBaseSite site{.name = QStringLiteral("North"), .latitude = 47.123456789, .longitude = -8.987654321, .altitude = 123.456, .accuracy = 0.3, .antennaHeight = 1.524};
    QVERIFY(settings->saveBaseSite(site));
    QVERIFY(settings->saveBaseSite({.name = QStringLiteral("South"), .latitude = -33.5, .longitude = 8.25}));
    QVERIFY2(panel.create(), qPrintable(panel.engine.lastError()));
    const BaseSiteControls sites{panel};
    GPSTest::MessageDialog dialog;
    QVERIFY(sites.complete());
    QVERIFY(sites.preview->isVisible() && sites.use->isEnabled());
    const QString text = sites.preview->property("text").toString();
    QVERIFY(text.contains(QStringLiteral("47.123456789")) && text.contains(QStringLiteral("-8.987654321")));
    QVERIFY(text.contains(QStringLiteral("405.0394 ft")) && text.contains(QStringLiteral("0.30 m")));
    QVERIFY(text.contains(QStringLiteral("5.0000 ft")));
    QVERIFY(text.contains(QStringLiteral("410.0394 ft")));
    units->verticalDistanceUnits()->setRawValue(UnitsSettings::VerticalDistanceUnitsMeters);
    units->horizontalDistanceUnits()->setRawValue(UnitsSettings::HorizontalDistanceUnitsFeet);
    QVERIFY(sites.preview->property("text").toString().contains(QStringLiteral("123.4560 m")));
    QVERIFY(sites.preview->property("text").toString().contains(QStringLiteral("124.9800 m")));
    QVERIFY(sites.preview->property("text").toString().contains(QStringLiteral("1.5240 m")));
    QVERIFY(sites.preview->property("text").toString().contains(QStringLiteral("0.98 ft")));
    QCOMPARE(settings->fixedBasePosition().latitude, 0.);
    QVERIFY(QMetaObject::invokeMethod(sites.use, "click"));
    QVERIFY(!sites.use->isEnabled());
    QVERIFY(sites.match->property("text").toString().contains(QStringLiteral("matches")));
    QCOMPARE(settings->fixedBasePosition().antennaHeight, site.antennaHeight);
    settings->fixedBaseAntennaHeight()->setRawValue(0.);
    QVERIFY(sites.use->isEnabled());
    QVERIFY(QMetaObject::invokeMethod(sites.use, "click"));
    QVERIFY(!sites.use->isEnabled());
    settings->fixedBasePositionLongitude()->setRawValue(site.longitude + 0.000000001);
    QVERIFY(sites.use->isEnabled());
    QVERIFY(sites.match->property("text").toString().contains(QStringLiteral("differs")));

    QVERIFY(sites.name->setProperty("text", site.name));
    QCOMPARE(sites.save->property("text").toString(), QStringLiteral("Replace Site"));
    QVERIFY(QMetaObject::invokeMethod(sites.save, "click"));
    QCOMPARE(settings->baseSites().first(), site);
    settings->fixedBasePositionAccuracy()->setRawValue(0.75);
    QVERIFY(dialog.accept());
    QVERIFY(dialog.open());
    QCOMPARE(settings->baseSites().first(), site);
    // Another panel can replace the site without changing the list of names.
    site.altitude = 17.;
    QVERIFY(settings->saveBaseSite(site));
    QVERIFY(dialog.accept());
    QCOMPARE(settings->baseSites().first(), site);
    QVERIFY(dialog.accept());
    QVERIFY(!dialog.open());
    QCOMPARE(settings->baseSites().first().accuracy, 0.75);
    QCOMPARE(sites.picker->property("currentText").toString(), site.name);
    QVERIFY(!sites.use->isEnabled());
}

void GPSReceiverSettingsTest::_cancelSiteConfirmation_data()
{
    QTest::addColumn<bool>("remove");
    QTest::newRow("replace") << false;
    QTest::newRow("delete") << true;
}

void GPSReceiverSettingsTest::_cancelSiteConfirmation()
{
    QFETCH(bool, remove);
    Panel panel(gpsReceiverManufacturerForType(GPSType::ublox));
    auto* const settings = panel.settings.settings;
    settings->useFixedBasePosition()->setRawValue(static_cast<int>(BaseModeDefinition::Mode::BaseFixed));
    const auto original = sampleBaseSite();
    QVERIFY(settings->saveBaseSite(original));
    QVERIFY2(panel.create(), qPrintable(panel.engine.lastError()));
    const BaseSiteControls sites{panel};
    QVERIFY(sites.complete());
    QVERIFY(sites.name->setProperty("text", original.name));
    GPSTest::MessageDialog dialog;
    QVERIFY(QMetaObject::invokeMethod(remove ? sites.remove : sites.save, "click"));
    QVERIFY(dialog.text().contains(original.name));
    QVERIFY(dialog.cancel());
    QCOMPARE(settings->baseSites(), QList<RTKBaseSite>{original});
}

void GPSReceiverSettingsTest::_surveyProgress_data()
{
    QTest::addColumn<GPSType>("family");
    QTest::addColumn<QString>("durationLabel");
    QTest::addColumn<bool>("durationTarget");
    QTest::addColumn<bool>("durationBar");
    QTest::addColumn<bool>("accuracyTarget");
    QTest::newRow("u-blox") << GPSType::ublox << "Duration" << true << true << true;
    QTest::newRow("quectel") << GPSType::quectel << "Accepted observation time" << true << true << false;
    QTest::newRow("trimble") << GPSType::trimble << "Averaging" << true << false << false;
    QTest::newRow("septentrio") << GPSType::septentrio << "Averaging" << false << false << false;
    QTest::newRow("femtomes") << GPSType::femto << "Averaging" << false << false << false;
}

void GPSReceiverSettingsTest::_surveyProgress()
{
    using namespace std::chrono_literals;
    QFETCH(GPSType, family);
    QFETCH(QString, durationLabel);
    QFETCH(bool, durationTarget);
    QFETCH(bool, durationBar);
    QFETCH(bool, accuracyTarget);
    SettingsManager::instance()->unitsSettings()->horizontalDistanceUnits()->setRawValue(UnitsSettings::HorizontalDistanceUnitsMeters);
    ScriptedGPSReceiver harness;
    GPSReceiver& receiver = harness.receiver;
    // The application defers normal telemetry. Survey rows must still match the status on the same report.
    QVERIFY(!receiver.facts()->active()->sendValueChangedSignals());
    auto config = receiverConfiguration(gpsReceiverManufacturerForType(family));
    useTcp(config);
    receiver.setConfiguration(config);
    receiver.setPersistentChangesAllowed(true);
    QVERIFY(receiver.connectReceiver());
    auto* worker = harness.workers.current();
    GPSTest::QmlEngine engine;
    auto status = createReceiverStatus(engine, &receiver);
    QVERIFY2(status, qPrintable(engine.lastError()));
    auto* duration = status->findChild<QQuickItem*>(QStringLiteral("rtkSurveyDuration"));
    auto* accuracy = status->findChild<QQuickItem*>(QStringLiteral("rtkSurveyAccuracy"));
    auto* timeProgress = status->findChild<QQuickItem*>(QStringLiteral("rtkSurveyDurationProgress"));
    auto* accuracyProgress = status->findChild<QQuickItem*>(QStringLiteral("rtkSurveyAccuracyProgress"));
    auto* text = status->findChild<QQuickItem*>(QStringLiteral("rtkReceiverStatus"));
    QVERIFY(duration && accuracy && timeProgress && accuracyProgress && text);
    worker->ready();
    QVERIFY(duration->isVisible());
    QVERIFY(!timeProgress->isVisible() && !accuracyProgress->isVisible());
    worker->survey({.meanAccuracyMeters = 8.0, .duration = 90s, .active = true});
    QVERIFY(duration->isVisible());
    QCOMPARE(duration->property("label").toString(), durationLabel);
    QCOMPARE(timeProgress->isVisible(), durationBar);
    QCOMPARE(accuracyProgress->isVisible(), accuracyTarget);
    QCOMPARE(duration->property("labelText").toString(), durationTarget ? QStringLiteral("1m 30s of 3m 00s") : QStringLiteral("1m 30s"));
    if (durationBar) {
        QCOMPARE(timeProgress->property("value").toDouble(), 0.5);
    }
    if (accuracyTarget) {
        QCOMPARE(accuracyProgress->property("value").toDouble(), 0.25);
        QCOMPARE(accuracy->property("labelText").toString(), QStringLiteral("8.00 m (limit 2.00 m)"));
        worker->survey({.meanAccuracyMeters = 2.0001, .duration = 180s, .active = true});
        QCOMPARE(duration->property("labelText").toString(), QStringLiteral("3m 00s · minimum met"));
        QCOMPARE(accuracy->property("labelText").toString(), QStringLiteral("2.0001 m (limit 2.0000 m)"));
        worker->survey({.meanAccuracyMeters = 2.0, .duration = 181s, .active = true});
        QCOMPARE(accuracy->property("labelText").toString(), QStringLiteral("2.00 m (limit 2.00 m)"));
        QVERIFY(text->property("text").toString().contains(QStringLiteral("receiver confirmation")));
    } else {
        QCOMPARE(accuracy->property("labelText").toString(), QStringLiteral("8.00 m"));
    }
    worker->survey({.meanAccuracyMeters = 8.0, .duration = 360s, .active = true});
    QCOMPARE(text->property("warning").toBool(), accuracyTarget);
    if (durationBar) {
        QCOMPARE(timeProgress->property("value").toDouble(), 1.0);
        QCOMPARE(duration->property("labelText").toString(), QStringLiteral("6m 00s · minimum met"));
    } else if (durationTarget) {
        QCOMPARE(duration->property("labelText").toString(), QStringLiteral("6m 00s (target 3m 00s)"));
    }
    if (family == GPSType::quectel) {
        QVERIFY(text->property("text").toString().contains(QStringLiteral("receiver confirmation")));
    }
    worker->survey({.duration = 361s, .active = true});
    QVERIFY(!accuracy->isVisible() && !accuracyProgress->isVisible());
    QVERIFY(!text->property("warning").toBool());
    worker->survey({.meanAccuracyMeters = 0.0, .duration = 362s, .active = true});
    if (accuracyTarget) {
        QCOMPARE(accuracyProgress->property("value").toDouble(), 1.0);
    }
    worker->survey({.meanAccuracyMeters = 1.25, .duration = 363s, .valid = true});
    QVERIFY(!timeProgress->isVisible() && !accuracyProgress->isVisible());
    QCOMPARE(duration->property("labelText").toString(), QStringLiteral("6m 03s"));
    QCOMPARE(accuracy->property("labelText").toString(), QStringLiteral("1.25 m"));
    worker->survey({.meanAccuracyMeters = 3.0, .duration = 1s, .valid = true, .active = true});
    QCOMPARE(timeProgress->isVisible(), durationBar);
    QCOMPARE(accuracyProgress->isVisible(), accuracyTarget);
    QCOMPARE(accuracy->property("label").toString(), QStringLiteral("Current Accuracy"));
    QCOMPARE(duration->property("labelText").toString(), durationTarget ? QStringLiteral("1s of 3m 00s") : QStringLiteral("1s"));
    worker->survey({.meanAccuracyMeters = 1.0, .duration = 25h + 61s, .valid = true});
    QCOMPARE(duration->property("labelText").toString(), QStringLiteral("25h 01m 01s"));
    receiver.disconnectReceiver();
    QVERIFY(!duration->isVisible() && !accuracy->isVisible());
}

void GPSReceiverSettingsTest::_surveyProgressFitsDrawer()
{
    using namespace std::chrono_literals;
    SettingsManager::instance()->unitsSettings()->horizontalDistanceUnits()->setRawValue(UnitsSettings::HorizontalDistanceUnitsFeet);
    ScriptedGPSReceiver harness;
    QVERIFY(connectOverTcp(harness.receiver));
    harness.workers.current()->ready();
    harness.workers.current()->survey({.meanAccuracyMeters = 8.0, .duration = 360s, .active = true});

    constexpr int width = 200;
    GPSTest::QmlWindowFixture window(width, 800);
    GPSTest::QmlEngine engine;
    auto status = createReceiverStatus(engine, &harness.receiver, width);
    QVERIFY2(status, qPrintable(engine.lastError()));
    auto* item = qobject_cast<QQuickItem*>(status.get());
    QVERIFY(item && window.show(item));
    QVERIFY(window.waitForPolish());
    verifyLabelFits(item, harness.receiver.statusText(), width, true);
    verifyLabelFits(item, QStringLiteral("6m 00s · minimum met"), width);
    verifyLabelFits(item, QStringLiteral("26.25 ft (limit 6.56 ft)"), width);
}

void GPSReceiverSettingsTest::_surveyResult()
{
    RTKSettingsFixture settings(gpsReceiverManufacturerForType(GPSType::ublox));
    SettingsManager::instance()->unitsSettings()->verticalDistanceUnits()->setRawValue(UnitsSettings::VerticalDistanceUnitsMeters);
    AppReceiver base;
    QVERIFY(base.connect());
    base.facts()->fixType()->setRawValue(static_cast<int>(GPSFixQuality::Fix3D));
    base.satellites({.used = 12});
    base.facts()->antennaState()->setRawValue(static_cast<int>(GPSIntegrityReport::AntennaState::Ok));

    constexpr int width = 200;
    GPSTest::QmlWindowFixture window(width, 900);
    GPSTest::QmlEngine engine;
    auto status = createReceiverStatus(engine, nullptr, width);
    QVERIFY2(status, qPrintable(engine.lastError()));
    auto* item = qobject_cast<QQuickItem*>(status.get());
    QVERIFY(item && window.show(item));
    const auto row = [item](const char* name) { return item->findChild<QQuickItem*>(QString::fromLatin1(name)); };
    auto* latitude = row("rtkSurveyLatitude");
    auto* longitude = row("rtkSurveyLongitude");
    auto* height = row("rtkSurveyHeight");
    auto* problem = row("rtkSurveySaveProblem");
    auto* save = row("rtkSurveySaveButton");
    QVERIFY(latitude && longitude && height && problem && save);
    base.survey(0.5, true);
    QVERIFY(!latitude->isVisible() && !problem->isVisible() && !save->isVisible());
    base.survey(0.5);
    QVERIFY(latitude->isVisible() && longitude->isVisible() && height->isVisible() && save->isVisible());
    QVERIFY(!problem->isVisible());
    QVERIFY(window.waitForPolish());
    verifyLabelFits(item, QStringLiteral("47.123456789"), width);
    verifyLabelFits(item, QStringLiteral("8.987654321"), width);
    verifyLabelFits(item, QStringLiteral("512.25 m"), width);
    qreal bottom = 0;
    for (const auto* name : {"rtkFixType", "rtkSurveyDuration", "rtkSurveyAccuracy", "rtkSurveyLatitude", "rtkSurveyLongitude", "rtkSurveyHeight", "rtkSurveyCompletePrompt",
                             "rtkSurveySaveButton", "rtkSatellites", "rtkAntenna"}) {
        auto* field = row(name);
        QVERIFY2(field && field->isVisible(), name);
        const auto bounds = field->mapRectToItem(item, field->boundingRect());
        QVERIFY2(bounds.top() >= bottom, name);
        bottom = bounds.bottom();
    }

    // A revised position must refresh even if both results are saveable.
    auto revised = kSurveyedPosition;
    revised.longitudeDegrees = -120.5;
    base.survey(0.5, false, revised);
    QCOMPARE(longitude->property("labelText").toString(), QStringLiteral("-120.500000000"));
    base.survey(std::nullopt);
    QVERIFY(latitude->isVisible() && height->isVisible() && !save->isVisible());
    QVERIFY(problem->isVisible() && problem->property("text").toString().contains(QStringLiteral("accuracy")));
    base.survey(std::nullopt, false, {.latitudeDegrees = 0, .longitudeDegrees = 0});
    QVERIFY(latitude->isVisible() && longitude->isVisible() && !height->isVisible());
    QVERIFY(problem->isVisible() && problem->property("text").toString().contains(QStringLiteral("height")));
    base.survey(0.5, false, {});
    QVERIFY(!latitude->isVisible() && !longitude->isVisible() && !height->isVisible());
    QVERIFY(problem->isVisible() && problem->property("text").toString().contains(QStringLiteral("coordinates")));
    base.survey(0.5, true);
    QVERIFY(!latitude->isVisible() && !problem->isVisible() && !save->isVisible());
    base.survey(0.0);
    QVERIFY(latitude->isVisible() && save->isVisible() && !problem->isVisible());
    base.disconnect();
    QVERIFY(!latitude->isVisible() && !save->isVisible() && !problem->isVisible());
}

void GPSReceiverSettingsTest::_surveyRestartDuringCompletion()
{
    RTKSettingsFixture settings(gpsReceiverManufacturerForType(GPSType::ublox));
    AppReceiver base;
    QVERIFY(base.connect());
    GPSTest::QmlEngine engine;
    auto status = createReceiverStatus(engine);
    QVERIFY2(status, qPrintable(engine.lastError()));
    auto* problem = status->findChild<QQuickItem*>(QStringLiteral("rtkSurveySaveProblem"));
    auto* prompt = status->findChild<QQuickItem*>(QStringLiteral("rtkSurveyCompletePrompt"));
    auto* progress = status->findChild<QQuickItem*>(QStringLiteral("rtkSurveyDurationProgress"));
    QVERIFY(problem && prompt && progress);

    QObject observer;
    connect(base.facts(), &GPSReceiverFactGroup::currentBasePositionChanged, &observer, [&] { base.survey(6.0, true); }, Qt::SingleShotConnection);
    base.survey(0.75);
    QVERIFY2(!problem->isVisible(), qPrintable(problem->property("text").toString()));
    QVERIFY(!prompt->isVisible());
    QVERIFY(progress->isVisible());
}

void GPSReceiverSettingsTest::_surveyCompletePrompt()
{
    RTKSettingsFixture settings(gpsReceiverManufacturerForType(GPSType::ublox));
    AppReceiver base;
    QVERIFY(base.connect());
    QCOMPARE(GPSManager::instance()->receiver()->activeBaseMode(), int(BaseModeDefinition::Mode::BaseSurveyIn));
    GPSTest::QmlEngine engine;
    // The status shows the application's receiver, whose position GPSManager saves.
    auto status = createReceiverStatus(engine);
    QVERIFY2(status, qPrintable(engine.lastError()));
    auto* prompt = status->findChild<QObject*>(QStringLiteral("rtkSurveyCompletePrompt"));
    auto* save = status->findChild<QObject*>(QStringLiteral("rtkSurveySaveButton"));
    auto* accuracy = status->findChild<QQuickItem*>(QStringLiteral("rtkSurveyAccuracy"));
    QVERIFY(prompt && save && accuracy);
    // Still surveying: nothing to keep yet.
    base.survey(0.75, true);
    QVERIFY(!prompt->property("visible").toBool());
    QVERIFY(!GPSManager::instance()->saveCurrentBasePosition());
    QVERIFY(!base.facts()->canSaveCurrentBasePosition());

    // A position without a known accuracy cannot start a fixed base.
    base.survey(std::nullopt);
    QVERIFY(!accuracy->isVisible());
    QVERIFY(!prompt->property("visible").toBool());
    QVERIFY(!GPSManager::instance()->saveCurrentBasePosition());
    QCOMPARE(settings.settings->fixedBasePositionLatitude()->rawValue().toDouble(), 0.0);
    QCOMPARE(settings.settings->fixedBasePositionAccuracy()->rawValue().toDouble(), 0.0);

    base.survey(0.0);
    QVERIFY(accuracy->isVisible());
    QVERIFY(prompt->property("visible").toBool());
    QVERIFY(save->property("visible").toBool());
    // A settings observer overwrites an earlier field while the save is in progress.
    base.survey(0.75);
    QObject observer;
    connect(
        settings.settings->fixedBasePositionAccuracy(), &Fact::rawValueChanged, &observer, [&] { settings.settings->fixedBasePositionLatitude()->setRawValue(1.0); },
        Qt::SingleShotConnection);
    QVERIFY(QMetaObject::invokeMethod(save, "click"));
    QVERIFY(prompt->property("warning").toBool());
    QVERIFY(prompt->property("text").toString().contains(QStringLiteral("could not be saved")));
    QVERIFY(save->property("visible").toBool());
    QVERIFY(!base.facts()->currentBasePositionSaved());
    QCOMPARE(settings.settings->fixedBasePositionLatitude()->rawValue().toDouble(), 0.0);
    QCOMPARE(settings.settings->fixedBasePositionLongitude()->rawValue().toDouble(), 0.0);
    QCOMPARE(settings.settings->fixedBasePositionAltitude()->rawValue().toDouble(), 0.0);
    QCOMPARE(settings.settings->fixedBasePositionAccuracy()->rawValue().toDouble(), 0.0);

    auto other = createReceiverStatus(engine);
    QVERIFY2(other, qPrintable(engine.lastError()));
    auto* otherPrompt = other->findChild<QObject*>(QStringLiteral("rtkSurveyCompletePrompt"));
    auto* otherSave = other->findChild<QObject*>(QStringLiteral("rtkSurveySaveButton"));
    QVERIFY(otherPrompt && otherSave);
    // Repeating the failed result keeps the warning. A new result has no failed save of its own.
    base.survey(0.75);
    QVERIFY(prompt->property("warning").toBool());
    QVERIFY(otherPrompt->property("warning").toBool());
    base.survey(0.5);
    QVERIFY(!prompt->property("warning").toBool());
    QVERIFY(!otherPrompt->property("warning").toBool());
    QVERIFY(save->property("visible").toBool());
    base.survey(0.75);
    settings.settings->fixedBaseAntennaHeight()->setRawValue(1.25);
    QVERIFY(QMetaObject::invokeMethod(save, "click"));
    QCOMPARE(settings.settings->fixedBasePositionLatitude()->rawValue().toDouble(), kSurveyedPosition.latitudeDegrees);
    QCOMPARE(settings.settings->fixedBasePositionAccuracy()->rawValue().toDouble(), 0.75);
    QCOMPARE(settings.settings->fixedBaseAntennaHeight()->rawValue().toDouble(), 0.);
    QVERIFY(!save->property("visible").toBool());
    QVERIFY(!prompt->property("warning").toBool());
    QVERIFY(prompt->property("text").toString().contains(QStringLiteral("saved")));

    // Both views keep the saved state for identical reports, and offer to save a revised result.
    base.survey(0.75);
    QVERIFY(!save->property("visible").toBool());
    QVERIFY(!otherSave->property("visible").toBool());
    base.survey(0.5);
    QVERIFY(save->property("visible").toBool());
    QVERIFY(otherSave->property("visible").toBool());
    QCOMPARE(settings.settings->fixedBasePositionAccuracy()->rawValue().toDouble(), 0.75);
    QVERIFY(QMetaObject::invokeMethod(otherSave, "click"));
    QCOMPARE(settings.settings->fixedBasePositionAccuracy()->rawValue().toDouble(), 0.5);
    QVERIFY(!save->property("visible").toBool());

    // Starting another survey revokes the previous result even when the new report carries a valid position.
    base.survey(0.75, true);
    QVERIFY(!GPSManager::instance()->saveCurrentBasePosition());
    QCOMPARE(settings.settings->fixedBasePositionAccuracy()->rawValue().toDouble(), 0.5);
    base.survey(0.75);
    QVERIFY(save->property("visible").toBool());
    QVERIFY(otherSave->property("visible").toBool());
}

void GPSReceiverSettingsTest::_surveyPositionReplaced()
{
    RTKSettingsFixture settings(gpsReceiverManufacturerForType(GPSType::ublox));
    AppReceiver base;
    QVERIFY(base.connect());
    base.survey(0.75);
    QObject observer;
    int saved = 0;
    connect(base.facts(), &GPSReceiverFactGroup::currentBasePositionChanged, &observer, [&] {
        if (base.facts()->currentBasePositionSaved()) {
            ++saved;
            const auto position = base.facts()->currentBasePosition();
            QVERIFY(position);
            QCOMPARE(settings.settings->fixedBasePositionLatitude()->rawValue().toDouble(), position->position.latitudeDegrees);
            QCOMPARE(settings.settings->fixedBasePositionLongitude()->rawValue().toDouble(), position->position.longitudeDegrees);
            QCOMPARE(settings.settings->fixedBasePositionAltitude()->rawValue().toDouble(), position->position.altitudeMeters);
            QCOMPARE(settings.settings->fixedBasePositionAccuracy()->rawValue().toFloat(), position->accuracyMeters);
        }
    });
    QVERIFY(GPSManager::instance()->saveCurrentBasePosition());
    auto revised = kSurveyedPosition;
    revised.longitudeDegrees += 0.001;
    revised.altitudeMeters += 0.123456;
    base.survey(0.75, false, revised);
    QVERIFY(!base.facts()->currentBasePositionSaved());
    QCOMPARE(settings.settings->fixedBasePositionLongitude()->rawValue().toDouble(), kSurveyedPosition.longitudeDegrees);
    QVERIFY(GPSManager::instance()->saveCurrentBasePosition());
    QCOMPARE(settings.settings->fixedBasePositionLongitude()->rawValue().toDouble(), revised.longitudeDegrees);
    QCOMPARE(saved, 2);
}

void GPSReceiverSettingsTest::_surveySaveFromObserver()
{
    RTKSettingsFixture settings(gpsReceiverManufacturerForType(GPSType::ublox));
    AppReceiver base;
    QVERIFY(base.connect());
    base.survey(0.75);
    QObject observer;
    QList<bool> saves;
    connect(base.facts()->currentAccuracy(), &Fact::rawValueChanged, &observer, [&] { saves.append(GPSManager::instance()->saveCurrentBasePosition()); });

    base.survey(0.5);
    QCOMPARE(settings.settings->fixedBasePositionAccuracy()->rawValue().toDouble(), 0.5);
    base.survey(std::nullopt);
    base.survey(0.75);
    base.survey(0.5, true);
    base.survey(0.75);
    base.disconnect();
    QCOMPARE(saves, (QList<bool>{true, false, true, false, true, false}));
}

void GPSReceiverSettingsTest::_surveySaveReentry()
{
    RTKSettingsFixture settings(gpsReceiverManufacturerForType(GPSType::ublox));
    AppReceiver base;
    QVERIFY(base.connect());
    base.survey(0.75);
    QObject observer;
    std::optional<bool> nestedSave;
    connect(
        settings.settings->fixedBasePositionLatitude(), &Fact::rawValueChanged, &observer,
        [&] {
            base.survey(0.5);
            nestedSave = GPSManager::instance()->saveCurrentBasePosition();
        },
        Qt::SingleShotConnection);

    QVERIFY(GPSManager::instance()->saveCurrentBasePosition());
    QCOMPARE(nestedSave, std::optional(false));
    QCOMPARE(settings.settings->fixedBasePositionAccuracy()->rawValue().toDouble(), 0.75);
    QVERIFY(!base.facts()->currentBasePositionSaved());
    QVERIFY(GPSManager::instance()->saveCurrentBasePosition());
    QVERIFY(base.facts()->currentBasePositionSaved());
    QCOMPARE(settings.settings->fixedBasePositionAccuracy()->rawValue().toDouble(), 0.5);

    // If a save fails while a new report arrives, only the attempted result owns that failure.
    base.survey(0.25);
    connect(
        settings.settings->fixedBasePositionAccuracy(), &Fact::rawValueChanged, &observer,
        [&] {
            base.survey(0.125);
            settings.settings->fixedBasePositionLatitude()->setRawValue(1.0);
        },
        Qt::SingleShotConnection);
    QVERIFY(!GPSManager::instance()->saveCurrentBasePosition());
    QVERIFY(!base.facts()->basePositionSaveFailed());
    QVERIFY(!base.facts()->currentBasePositionSaved());
    QCOMPARE(settings.settings->fixedBasePositionAccuracy()->rawValue().toDouble(), 0.5);
    QVERIFY(GPSManager::instance()->saveCurrentBasePosition());
    QCOMPARE(settings.settings->fixedBasePositionAccuracy()->rawValue().toDouble(), 0.125);
}

void GPSReceiverSettingsTest::_saveIdenticalSurvey_data()
{
    QTest::addColumn<SurveyChange>("change");
    QTest::addColumn<bool>("fail");
    QTest::newRow("repeat-success") << SurveyChange::Repeat << false;
    QTest::newRow("repeat-failure") << SurveyChange::Repeat << true;
    QTest::newRow("restart-success") << SurveyChange::Restart << false;
    QTest::newRow("restart-failure") << SurveyChange::Restart << true;
    QTest::newRow("reconnect-success") << SurveyChange::Reconnect << false;
    QTest::newRow("reconnect-failure") << SurveyChange::Reconnect << true;
}

void GPSReceiverSettingsTest::_saveIdenticalSurvey()
{
    QFETCH(SurveyChange, change);
    QFETCH(bool, fail);
    RTKSettingsFixture settings(gpsReceiverManufacturerForType(GPSType::ublox));
    AppReceiver base;
    QVERIFY(base.connect());
    base.survey(0.75);
    QObject observer;
    connect(
        settings.settings->fixedBasePositionAccuracy(), &Fact::rawValueChanged, &observer,
        [&] {
            if (change == SurveyChange::Reconnect) {
                base.disconnect();
                QVERIFY(base.connect());
            } else if (change == SurveyChange::Restart) {
                base.survey(0.75, true);
            }
            base.survey(0.75);
            if (fail) {
                settings.settings->fixedBasePositionLatitude()->setRawValue(1.0);
            }
        },
        Qt::SingleShotConnection);

    QCOMPARE(GPSManager::instance()->saveCurrentBasePosition(), !fail);
    QCOMPARE(settings.settings->fixedBasePositionAccuracy()->rawValue().toDouble(), fail ? 0.0 : 0.75);
    QVERIFY(base.facts()->canSaveCurrentBasePosition());
    QCOMPARE(base.facts()->currentBasePositionSaved(), change == SurveyChange::Repeat && !fail);
    QCOMPARE(base.facts()->basePositionSaveFailed(), change == SurveyChange::Repeat && fail);
}

void GPSReceiverSettingsTest::_surveySaveOwnership()
{
    RTKSettingsFixture settings(gpsReceiverManufacturerForType(GPSType::ublox));
    AppReceiver base;
    QVERIFY(base.connect());
    base.survey(0.75);
    ScriptedGPSReceiver other;
    QVERIFY(connectOverTcp(other.receiver));
    other.workers.current()->ready();
    other.workers.current()->survey({.position = kSurveyedPosition, .meanAccuracyMeters = 0.5, .valid = true});

    GPSTest::QmlEngine engine;
    auto status = createReceiverStatus(engine, &other.receiver);
    QVERIFY2(status, qPrintable(engine.lastError()));
    // Only Qt's debug build warns
    ignoreLogMessage("default", QtWarningMsg, QRegularExpression(QStringLiteral("Property \"facts\" invalid, read-only or does not exist")));
    QVERIFY(!status->setProperty("facts", QVariant::fromValue(base.facts())));
    QCOMPARE(status->property("facts").value<GPSReceiverFactGroup*>(), other.receiver.facts());
    auto* accuracy = status->findChild<QQuickItem*>(QStringLiteral("rtkSurveyAccuracy"));
    auto* prompt = status->findChild<QQuickItem*>(QStringLiteral("rtkSurveyCompletePrompt"));
    auto* save = status->findChild<QQuickItem*>(QStringLiteral("rtkSurveySaveButton"));
    QVERIFY(accuracy && prompt && save);
    QVERIFY(accuracy->isVisible());
    QVERIFY(!prompt->isVisible());
    QVERIFY(!save->isVisible());
    // Even a stale signal from the hidden button must not save a different receiver's position.
    QVERIFY(QMetaObject::invokeMethod(save, "clicked"));
    QVERIFY(!base.facts()->currentBasePositionSaved());
    QCOMPARE(settings.settings->fixedBasePositionAccuracy()->rawValue().toDouble(), 0.0);
}

void GPSReceiverSettingsTest::_surveyDecision()
{
    Panel panel(gpsReceiverManufacturerForType(GPSType::ublox));
    QVERIFY2(panel.create(), qPrintable(panel.engine.lastError()));
    auto* reuse = panel.find("rtkContinueSurvey");
    auto* discard = panel.find("rtkDiscardSurvey");
    auto* replace = panel.find("rtkReplaceSurvey");
    auto* connect = panel.find("rtkConnectButton");
    auto* leave = panel.find("rtkLeaveSurvey");
    auto* identityWarning = panel.find("rtkSurveyIdentityWarning");
    QVERIFY(reuse && discard && replace && connect && leave && identityWarning);
    GPSReceiver& receiver = panel.receiver.gps;
    QVERIFY(receiver.connectReceiver());
    QVERIFY(!discard->isVisible());
    const auto protect = [&] {
        panel.receiver.worker()->fail(GPSConnectionError::ConsentRequired, QStringLiteral("Survey running"));
        panel.receiver.workers.finishRetired();
        QVERIFY(!connect->isVisible());
        QVERIFY(discard->isVisible());
        QVERIFY(!discard->property("checked").toBool());
        QVERIFY(!replace->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(replace, "clicked"));
        QVERIFY(!receiver.hasReceiver());
    };
    protect();
    QCOMPARE(identityWarning->isVisible(), receiver.serialSupported());
    QVERIFY(leave->isVisible());
    QVERIFY(QMetaObject::invokeMethod(leave, "click"));
    QVERIFY(!receiver.hasReceiver());
    QVERIFY(!leave->isVisible());
    QVERIFY(!identityWarning->isVisible());
    QVERIFY(connect->isVisible());
    QCOMPARE(panel.receiver.workers.count(), 1);
    QVERIFY(receiver.connectReceiver());
    QVERIFY(QMetaObject::invokeMethod(leave, "clicked"));
    QVERIFY(receiver.hasReceiver());
    protect();
    QVERIFY(reuse->isVisible());
    QVERIFY(QMetaObject::invokeMethod(reuse, "click"));
    QVERIFY(receiver.hasReceiver());
    QCOMPARE(panel.receiver.worker()->capturedConfig().surveyAction, GPSSurveyAction::Continue);

    protect();
    QVERIFY(QMetaObject::invokeMethod(discard, "click"));
    QVERIFY(!reuse->isEnabled());
    QVERIFY(replace->isEnabled());
    QVERIFY(QMetaObject::invokeMethod(replace, "click"));
    QVERIFY(receiver.hasReceiver());
    QCOMPARE(panel.receiver.worker()->capturedConfig().surveyAction, GPSSurveyAction::Replace);
    QVERIFY(!discard->isVisible());
    QVERIFY(connect->isVisible());
    protect();
}

void GPSReceiverSettingsTest::_siteAveraging()
{
    RTKSettingsFixture settings(kPassiveManufacturer);
    RTKSettings* const rtk = settings.settings;
    ManualScheduler scheduler;
    ScriptedGPSReceiver harness(&scheduler);
    GPSReceiver& receiver = harness.receiver;
    QVERIFY(connectOverTcp(receiver, receiverConfiguration(kPassiveManufacturer)));
    harness.workers.current()->ready();
    GPSTest::QmlEngine engine;
    auto status = createReceiverStatus(engine, &receiver);
    QVERIFY2(status, qPrintable(engine.lastError()));
    const auto find = [&status](const char* name) { return status->findChild<QQuickItem*>(QString::fromLatin1(name)); };
    auto* const start = find("gpsSiteAveragingStart");
    auto* const cancel = find("gpsSiteAveragingCancel");
    auto* const progress = find("gpsSiteAveragingProgress");
    auto* const message = find("gpsSiteAveragingStatus");
    auto* const problem = find("gpsSiteAveragingProblem");
    auto* const latitude = find("gpsSiteLatitude");
    auto* const name = find("gpsSiteName");
    auto* const notice = find("gpsSiteNotice");
    auto* const save = find("gpsSiteSave");
    QVERIFY(start && cancel && progress && message && problem && latitude && name && notice && save);
    const auto report = [&](GPSFixQuality quality) {
        auto fix = fixReport(quality, 47, 8);
        fix.navigation.altitudeEllipsoidMeters = 500;
        fix.navigation.horizontalAccuracyMeters = 0.03f;
        fix.navigation.verticalAccuracyMeters = 0.04f;
        harness.workers.current()->position(fix);
    };

    // Only an RTK fixed position offers averaging, and losing it says why averaging stopped.
    report(GPSFixQuality::RTKFloat);
    QVERIFY(!start->isVisible());
    report(GPSFixQuality::RTKFixed);
    QVERIFY(start->isVisible());
    QVERIFY(QMetaObject::invokeMethod(start, "click"));
    QVERIFY(!start->isVisible() && cancel->isVisible() && progress->isVisible());
    report(GPSFixQuality::RTKFloat);
    QVERIFY(problem->isVisible() && !cancel->isVisible() && !start->isVisible());

    report(GPSFixQuality::RTKFixed);
    // The longer time the user picks applies.
    constexpr int FIVE_MINUTES = 300;
    QVERIFY(find("gpsSiteAveragingTime")->setProperty("currentIndex", 1));
    QVERIFY(QMetaObject::invokeMethod(start, "click"));
    QVERIFY(!problem->isVisible());
    for (int second = 0; second <= FIVE_MINUTES; ++second) {
        report(GPSFixQuality::RTKFixed);
        QCOMPARE(progress->isVisible(), second < FIVE_MINUTES);
        QVERIFY(scheduler.advanceBy(std::chrono::seconds(1)));
    }
    QVERIFY(latitude->isVisible() && name->isVisible() && save->isVisible());
    QVERIFY(cancel->isVisible() && !start->isVisible());
    QVERIFY(!save->isEnabled());

    QVERIFY(fillBaseSites(*rtk));
    QVERIFY(name->setProperty("text", QStringLiteral("North field")));
    QVERIFY(notice->isVisible() && !save->isEnabled());
    QVERIFY(rtk->removeBaseSite(QStringLiteral("Site 0")));
    QVERIFY(!notice->isVisible());
    QVERIFY(QMetaObject::invokeMethod(save, "click"));
    QCOMPARE(rtk->baseSites().last().name, QStringLiteral("North field"));
    QCOMPARE(rtk->baseSites().last().altitude, 500.0);
    QVERIFY(message->property("text").toString().contains(QStringLiteral("North field")));
    QVERIFY(!name->isVisible() && !save->isVisible() && !cancel->isVisible());
    QVERIFY(start->isVisible());

    // Only the main receiver can become a base, and only while the site is still saved.
    auto* const averager = find("gpsSiteAverager");
    auto* const startBase = find("gpsSiteStartBase");
    QVERIFY(averager && startBase && !startBase->isVisible());
    QVERIFY(message->property("text").toString().contains(QStringLiteral("Fixed position")));
    QVERIFY(averager->setProperty("canStartBase", true));
    QVERIFY(startBase->isVisible());
    QVERIFY(!message->property("text").toString().contains(QStringLiteral("Fixed position")));
    QVERIFY(rtk->removeBaseSite(QStringLiteral("North field")));
    QVERIFY(!startBase->isVisible());

    // The toolbar drawer keeps coordinates private.
    QVERIFY(status->setProperty("collapseSurveyPosition", true));
    QVERIFY(!latitude->isVisible());
}

void GPSReceiverSettingsTest::_errorShownWithStatus()
{
    GPSTest::QmlWindowFixture window;
    Panel panel(gpsReceiverManufacturerForType(GPSType::ublox));
    QVERIFY2(panel.create(), qPrintable(panel.engine.lastError()));
    GPSReceiver& receiver = panel.receiver.gps;
    auto status = createReceiverStatus(panel.engine, &receiver);
    QVERIFY2(status, qPrintable(panel.engine.lastError()));
    auto* group = qobject_cast<QQuickItem*>(status.get());
    auto* error = status->findChild<QQuickItem*>(QStringLiteral("gpsReceiverError"));
    auto* inlineError = panel.find("rtkErrorMessage");
    QVERIFY(group && error && inlineError);
    QVERIFY(window.show(group));
    QVERIFY(!group->isVisible());

    QVERIFY(receiver.connectReceiver());
    expectLogMessage("GPS.Receiver.GPSReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("Failed to open")));
    panel.receiver.worker()->fail(GPSConnectionError::OpenFailed, QStringLiteral("Port busy"));
    verifyExpectedLogMessage();
    panel.receiver.workers.finishRetired();
    QVERIFY(!receiver.canDisconnect());
    // The error alone keeps the status visible beside a vehicle's GPS status.
    QVERIFY(group->isVisible() && error->isVisible());
    QVERIFY(error->property("warning").toBool());
    QVERIFY(error->property("text").toString().contains(QStringLiteral("Port busy")));

    // Only a host that hides the status shows the error with the settings.
    QVERIFY(!inlineError->isVisible());
    QVERIFY(panel.item->setProperty("showErrorMessage", true));
    QVERIFY(inlineError->isVisible() && inlineError->property("warning").toBool());
}

void GPSReceiverSettingsTest::_connectionDetails()
{
    ManualScheduler scheduler;
    ScriptedGPSReceiver main(&scheduler);
    ScriptedGPSReceiver position(&scheduler, {.positionOnly = true});
    auto configuration = receiverConfiguration(kPassiveManufacturer);
    useTcp(configuration);
    main.receiver.setConfiguration(configuration);
    ++configuration.tcpPort;
    position.receiver.setConfiguration(configuration);
    main.receiver.tick();
    position.receiver.tick();
    QVERIFY(main.workers.current() && position.workers.current());
    main.workers.current()->ready();
    position.workers.current()->ready();

    GPSTest::QmlEngine engine;
    auto status = createReceiverStatus(engine, &position.receiver, 320);
    QVERIFY2(status, qPrintable(engine.lastError()));
    auto* show = status->findChild<QQuickItem*>(QStringLiteral("gpsShowConnectionDetails"));
    auto* attempts = status->findChild<QQuickItem*>(QStringLiteral("gpsConnectionAttempts"));
    auto* waiting = status->findChild<QQuickItem*>(QStringLiteral("gpsWaitingForData"));
    auto* retry = status->findChild<QQuickItem*>(QStringLiteral("gpsRetryNow"));
    auto* failures = status->findChild<QQuickItem*>(QStringLiteral("gpsConnectionFailures"));
    auto* firstFix = status->findChild<QQuickItem*>(QStringLiteral("gpsFirstFix"));
    auto* guidance = status->findChild<QQuickItem*>(QStringLiteral("gpsFailureGuidance"));
    auto* outage = status->findChild<QQuickItem*>(QStringLiteral("gpsOutage"));
    auto* recovery = status->findChild<QQuickItem*>(QStringLiteral("gpsRecovery"));
    auto* clear = status->findChild<QQuickItem*>(QStringLiteral("gpsClearConnectionHistory"));
    auto* copy = status->findChild<QQuickItem*>(QStringLiteral("gpsCopyConnectionDetails"));
    QVERIFY(show && attempts && waiting && retry && failures && firstFix && guidance && outage && recovery && clear && copy);
    QVERIFY(waiting->isVisible());
    QVERIFY(!retry->isVisible());
    QVERIFY(!attempts->isVisible());
    QVERIFY(show->setProperty("checked", true));
    QVERIFY(attempts->isVisible());
    QCOMPARE(attempts->property("labelText").toString(), QStringLiteral("1"));
    QVERIFY(!failures->isVisible());

    expectLogMessage("GPS.Receiver.GPSReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("session ended")));
    position.workers.current()->fail(GPSConnectionError::DeviceError, QStringLiteral("<link lost>"));
    verifyExpectedLogMessage();
    QVERIFY(!waiting->isVisible());
    QVERIFY(retry->isVisible());
    QVERIFY(failures->isVisible());
    QVERIFY(failures->property("text").toString().contains(QStringLiteral("<link lost>")));
    QVERIFY(guidance->isVisible());
    QVERIFY(outage->isVisible());
    QVERIFY(!recovery->isVisible());
    QVERIFY(copy->isVisible());
    QVERIFY(!position.receiver.connectionReport().contains(QStringLiteral("<link lost>")));
    QVERIFY(scheduler.advanceBy(std::chrono::milliseconds(750)));
    QVERIFY(QMetaObject::invokeMethod(retry, "click"));
    QVERIFY(!retry->isVisible());
    QCOMPARE(attempts->property("labelText").toString(), QStringLiteral("2"));
    QVERIFY(failures->isVisible());
    auto* worker = position.workers.current();
    QVERIFY(worker);
    worker->ready();
    QVERIFY(!guidance->isVisible());
    QVERIFY(!outage->isVisible());
    QVERIFY(recovery->isVisible());
    QCOMPARE(recovery->property("labelText").toString(), QStringLiteral("750 ms"));
    QVERIFY(scheduler.advanceBy(std::chrono::seconds(3)));
    worker->recordDecodedMessage(scheduler.nowMs());
    position.receiver.tick();
    QVERIFY(!waiting->isVisible());
    QVERIFY(!firstFix->isVisible());
    worker->position(fixReport(GPSFixQuality::Fix3D, 47.25, 8.5));
    QVERIFY(firstFix->isVisible());
    QCOMPARE(firstFix->property("labelText").toString(), QStringLiteral("3s"));
    QVERIFY(QMetaObject::invokeMethod(clear, "click"));
    QVERIFY(!failures->isVisible());
    QVERIFY(!recovery->isVisible());
    QVERIFY(position.receiver.facts()->telemetryAvailable());
    QCOMPARE(position.workers.current(), worker);
    QVERIFY(!worker->stopped());
    QCOMPARE(position.receiver.diagnostics().uptimeSeconds, 3);
    QCOMPARE(position.receiver.diagnostics().connectedSeconds, 0);
    QCOMPARE(attempts->property("labelText").toString(), QStringLiteral("1"));
    QVERIFY(main.receiver.facts()->telemetryAvailable());
    QCOMPARE(main.receiver.diagnostics().attempts, 1);
    QCOMPARE(main.receiver.diagnostics().interruptions, 0);
    QVERIFY(main.receiver.diagnostics().failures.isEmpty());
}

void GPSReceiverSettingsTest::_copyConnectionDetails()
{
    if (QGuiApplication::platformName() != QStringLiteral("offscreen")) {
        QSKIP("The clipboard test requires Qt's isolated offscreen clipboard.");
    }
    ManualScheduler scheduler;
    ScriptedGPSReceiver position(&scheduler, {.positionOnly = true});
    auto& receiver = position.receiver;
    auto configuration = receiverConfiguration(kPassiveManufacturer);
    useTcp(configuration);
    receiver.setConfiguration(configuration);
    receiver.tick();
    auto* worker = position.workers.current();
    QVERIFY(worker);
    worker->ready();
    expectLogMessage("GPS.Receiver.GPSReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("session ended")));
    worker->fail(GPSConnectionError::DeviceError, QStringLiteral("private error text"));
    verifyExpectedLogMessage();
    receiver.retryNow();
    worker = position.workers.current();
    QVERIFY(worker);
    worker->ready(QStringLiteral("private serial number"));
    worker->recordDecodedMessage(scheduler.nowMs());
    worker->position(fixReport(GPSFixQuality::Fix3D, 47.123456, 8.654321));

    GPSTest::QmlWindowFixture window;
    GPSTest::QmlEngine engine;
    auto panel = createReceiverStatus(engine, &receiver);
    QVERIFY2(panel, qPrintable(engine.lastError()));
    auto* root = qobject_cast<QQuickItem*>(panel.get());
    QVERIFY(root);
    root->setParentItem(window.contentItem());
    auto* show = panel->findChild<QQuickItem*>(QStringLiteral("gpsShowConnectionDetails"));
    auto* copy = panel->findChild<QQuickItem*>(QStringLiteral("gpsCopyConnectionDetails"));
    QVERIFY(show && copy);
    QVERIFY(show->setProperty("checked", true));
    QVERIFY(copy->isVisible());
    auto* clipboard = QGuiApplication::clipboard();
    QVERIFY(clipboard);
    clipboard->clear();
    QVERIFY(QMetaObject::invokeMethod(copy, "click"));
    const QString text = clipboard->text();
    QCOMPARE(text, receiver.connectionReport());
    QVERIFY(text.contains(QStringLiteral("Position receiver")));
    QVERIFY(text.contains(QStringLiteral("Connection lost")));
    QVERIFY(!text.contains(QStringLiteral("private")));
    QVERIFY(!text.contains(configuration.tcpHost));
    QVERIFY(!text.contains(QStringLiteral("47.123456")));
    QVERIFY(!text.contains(QStringLiteral("8.654321")));

    ++configuration.tcpPort;
    receiver.setConfiguration(configuration);
    receiver.disconnectReceiver();
    QVERIFY(receiver.connectReceiver());
    QVERIFY(show->isVisible());
    QVERIFY(show->setProperty("checked", true));
    QVERIFY(copy->isVisible());
    QVERIFY(QMetaObject::invokeMethod(copy, "click"));
    QCOMPARE(clipboard->text(), receiver.connectionReport());
    QVERIFY(!clipboard->text().contains(QStringLiteral("Connection lost")));
}

void GPSReceiverSettingsTest::_unstableConnectionWarning()
{
    ManualScheduler scheduler;
    ScriptedGPSReceiver harness(&scheduler);
    auto& receiver = harness.receiver;
    auto configuration = receiverConfiguration(kPassiveManufacturer);
    useTcp(configuration);
    receiver.setConfiguration(configuration);
    receiver.tick();
    GPSTest::QmlEngine engine;
    auto panel = createReceiverStatus(engine, &receiver);
    QVERIFY2(panel, qPrintable(engine.lastError()));
    auto* warning = panel->findChild<QQuickItem*>(QStringLiteral("gpsUnstableConnection"));
    QVERIFY(warning);
    for (int attempt = 1; attempt <= 3; ++attempt) {
        QVERIFY(harness.workers.current());
        expectLogMessage("GPS.Receiver.GPSReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("session ended")));
        harness.workers.current()->fail(GPSConnectionError::OpenFailed);
        verifyExpectedLogMessage();
        QCOMPARE(warning->isVisible(), attempt == 3);
        receiver.retryNow();
    }
    harness.workers.current()->ready();
    QVERIFY(warning->isVisible());
    QVERIFY(scheduler.advanceBy(std::chrono::seconds(60)));
    receiver.tick();
    QVERIFY(!warning->isVisible());
    QCOMPARE(receiver.diagnostics().failures.size(), 3);
}

void GPSReceiverSettingsTest::_reconnectingOffersDisconnect()
{
    Panel panel(gpsReceiverManufacturerForType(GPSType::ublox));
    QVERIFY2(panel.create(), qPrintable(panel.engine.lastError()));
    auto* connect = panel.find("rtkConnectButton");
    auto* device = panel.find("rtkSerialDevice");
    QVERIFY(connect && device);
    GPSReceiver& receiver = panel.receiver.gps;
    // Only Connect automatically reconnects a lost receiver.
    panel.settings.autoConnect->setRawValue(true);
    QVERIFY(receiver.connectReceiver());
    panel.receiver.worker()->ready();
    expectLogMessage("GPS.Receiver.GPSReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("session ended")));
    panel.receiver.worker()->fail(GPSConnectionError::DeviceError);
    verifyExpectedLogMessage();
    QVERIFY(receiver.reconnecting());
    QVERIFY(!receiver.hasReceiver());
    QCOMPARE(connect->property("text").toString(), QCoreApplication::translate("GPSReceiverSettings", "Disconnect"));
    QVERIFY(connect->isEnabled());
    QVERIFY(!device->isEnabled());
    QVERIFY(QMetaObject::invokeMethod(connect, "click"));
    QVERIFY(!receiver.reconnecting());
    QVERIFY(device->isEnabled());
    QCOMPARE(connect->property("text").toString(), QCoreApplication::translate("GPSReceiverSettings", "Connect"));
    QCOMPARE(panel.receiver.workers.count(), 1);
}

void GPSReceiverSettingsTest::_tcpConnectionFields()
{
    Panel panel(gpsReceiverManufacturerForType(GPSType::ublox));
    QVERIFY2(panel.create(), qPrintable(panel.engine.lastError()));
    auto* host = panel.find("rtkTcpHost");
    auto* port = panel.find("rtkTcpPort");
    auto* device = panel.find("rtkSerialDevice");
    auto* connectionType = panel.find("rtkConnectionType");
    auto* consent = panel.find<QObject>("rtkPersistentChangesCheckBox");
    QVERIFY(host && port && device && connectionType && consent);
    RTKSettings* const settings = panel.settings.settings;
    GPSReceiver& receiver = panel.receiver.gps;
    QVERIFY(connectionType->isVisible());
    const bool serial = receiver.serialSupported();
    QCOMPARE(device->isVisible(), serial);
    QCOMPARE(host->isVisible() && port->isVisible(), !serial);
    settings->connectionType()->setRawValue(RTKSettings::Tcp);
    QVERIFY(host->isVisible() && port->isVisible());
    QVERIFY(!device->isVisible());
    settings->baseReceiverManufacturers()->setRawValue(gpsReceiverManufacturerForType(GPSType::quectel));
    QVERIFY(consent->property("visible").toBool());
    // Which settings withdraw the permission is GPSSettingsBindingsTest's; the checkbox follows the receiver.
    QVERIFY(QMetaObject::invokeMethod(consent, "click"));
    QVERIFY(consent->property("checked").toBool());
    settings->tcpHost()->setRawValue(QStringLiteral("bridge"));
    QVERIFY(!consent->property("checked").toBool());
    settings->tcpPort()->setRawValue(2101);
    QVERIFY(receiver.connectReceiver());
    QCOMPARE(receiver.activeEndpoint(), QStringLiteral("bridge:2101"));
    QVERIFY(!host->isEnabled() && !port->isEnabled());
}

void GPSReceiverSettingsTest::_roleSelectsFields()
{
    Panel panel(gpsReceiverManufacturerForType(GPSType::ublox));
    QVERIFY2(panel.create(), qPrintable(panel.engine.lastError()));
    auto* role = panel.find("rtkReceiverRole");
    auto* manufacturer = panel.find("rtkManufacturer");
    auto* survey = panel.find("rtkSurveyMode");
    auto* udpPort = panel.find("rtkUdpPort");
    auto* udpExplanation = panel.find("rtkUdpExplanation");
    auto* device = panel.find("rtkSerialDevice");
    auto* autoConnect = panel.find("rtkAutoConnect");
    auto* connect = panel.find("rtkConnectButton");
    auto* sendCorrections = panel.find("rtkSendCorrections");
    QVERIFY(role && manufacturer && survey && udpPort && udpExplanation && device && autoConnect && connect && sendCorrections);
    QVERIFY(!sendCorrections->isVisible());
    RTKSettings* const settings = panel.settings.settings;
    GPSReceiver& receiver = panel.receiver.gps;
    QVERIFY(role->isVisible() && manufacturer->isVisible() && survey->isVisible());
    QVERIFY(autoConnect->isVisible());
    QVERIFY(connect->isEnabled());

    // A receiver QGroundControl does not configure hides every base setting.
    settings->receiverRole()->setRawValue(RTKSettings::Passive);
    settings->forwardReceiverRtcm()->setRawValue(false);
    QVERIFY(!manufacturer->isVisible());
    QVERIFY(!survey->isVisible());
    QCOMPARE(device->isVisible(), receiver.serialSupported());
    QVERIFY(autoConnect->isVisible());
    QVERIFY(connect->isEnabled());
    QVERIFY(sendCorrections->isVisible());

    settings->connectionType()->setRawValue(RTKSettings::Udp);
    QVERIFY(!sendCorrections->isVisible());
    QVERIFY(udpPort->isVisible() && udpExplanation->isVisible());
    QVERIFY(!device->isVisible());
    QVERIFY(autoConnect->isVisible());
    QVERIFY(connect->isEnabled());
    QVERIFY(QMetaObject::invokeMethod(connect, "click"));
    QVERIFY(receiver.hasReceiver());
    QCOMPARE(panel.receiver.worker()->type(), GPSType::passive);
    QCOMPARE(receiver.activeRole(), RTKSettings::Passive);
    QVERIFY(!receiver.forwardingCorrections());
    receiver.disconnectReceiver();

    // UDP cannot carry base configuration.
    settings->receiverRole()->setRawValue(RTKSettings::ConfiguredBase);
    QVERIFY(udpPort->isVisible());
    QVERIFY(!connect->isEnabled());
    QVERIFY(udpExplanation->property("text").toString().contains(QStringLiteral("serial, TCP or Bluetooth")));
    settings->connectionType()->setRawValue(RTKSettings::Serial);
    QVERIFY(!udpPort->isVisible());
    QVERIFY(connect->isEnabled());
}

void GPSReceiverSettingsTest::_automaticManufacturer()
{
    Panel panel(GPS_AUTOMATIC_MANUFACTURER);
    QVERIFY2(panel.create(), qPrintable(panel.engine.lastError()));
    auto* manufacturer = panel.find<QObject>("rtkManufacturer");
    auto* explanation = panel.find("rtkAutomaticExplanation");
    auto* connect = panel.find<QObject>("rtkConnectButton");
    QVERIFY(manufacturer && explanation && connect);
    RTKSettings* const settings = panel.settings.settings;
    GPSReceiver& receiver = panel.receiver.gps;
    QCOMPARE(manufacturer->property("currentText").toString(), QStringLiteral("Detect automatically"));
    QVERIFY(explanation->isVisible());
    QVERIFY(explanation->property("text").toString().contains(QStringLiteral("identification queries")));
    QVERIFY(connect->property("enabled").toBool());
    // Until a receiver is identified, the base modes of every family are offered.
    settings->useFixedBasePosition()->setRawValue(2);
    QVERIFY(connect->property("enabled").toBool());
    settings->baseReceiverManufacturers()->setRawValue(gpsReceiverManufacturerForType(GPSType::ublox));
    QVERIFY(!explanation->isVisible());
    QVERIFY(!connect->property("enabled").toBool());
    settings->baseReceiverManufacturers()->setRawValue(GPS_AUTOMATIC_MANUFACTURER);
    QVERIFY(QMetaObject::invokeMethod(connect, "click"));
    QVERIFY(receiver.hasReceiver());
    QCOMPARE(panel.receiver.worker()->type(), GPSType::automatic);

    auto status = createReceiverStatus(panel.engine, &receiver);
    QVERIFY2(status, qPrintable(panel.engine.lastError()));
    auto* text = status->findChild<QObject*>(QStringLiteral("rtkReceiverStatus"));
    auto* detected = status->findChild<QQuickItem*>(QStringLiteral("rtkDetectedReceiver"));
    QVERIFY(text && detected);
    QCOMPARE(text->property("text").toString(), QStringLiteral("Connecting to receiver..."));
    panel.receiver.worker()->opened();
    QCOMPARE(text->property("text").toString(), QStringLiteral("Identifying receiver..."));
    QVERIFY(!detected->isVisible());
    panel.receiver.worker()->detected(GPSType::unicore);
    QVERIFY(detected->isVisible());
    QCOMPARE(detected->property("labelText").toString(), QStringLiteral("Unicore"));
    QCOMPARE(text->property("text").toString(), QStringLiteral("Configuring receiver..."));
    panel.receiver.worker()->ready();
    QCOMPARE(text->property("text").toString(), GPSReceiver::tr("Waiting for a valid base position before forwarding corrections."));
    panel.receiver.worker()->survey({.active = true});
    QCOMPARE(text->property("text").toString(), GPSReceiver::tr("Receiver-managed averaging active. Corrections are on hold."));
    panel.receiver.worker()->survey({.valid = true});
    QCOMPARE(text->property("text").toString(), GPSReceiver::tr("Receiver-managed averaging — no accuracy guarantee"));
    QVERIFY(detected->isVisible());
    receiver.disconnectReceiver();
    QVERIFY(!detected->isVisible());
}

void GPSReceiverSettingsTest::_automaticOffersQuectelConsent()
{
    Panel panel(GPS_AUTOMATIC_MANUFACTURER);
    QVERIFY2(panel.create(), qPrintable(panel.engine.lastError()));
    auto* consent = panel.find("rtkPersistentChangesCheckBox");
    auto* consentWarning = panel.find("rtkPersistentConsentWarning");
    auto* connect = panel.find<QObject>("rtkConnectButton");
    QVERIFY(consent && consentWarning && connect);
    // A factory LG290P needs this consent, so Automatic offers it and words it for an identified Quectel receiver.
    QVERIFY(consent->isVisible() && consentWarning->isVisible());
    QVERIFY(consent->property("text").toString().contains(QStringLiteral("if a Quectel receiver is identified")));
    const auto warnsOfSavedSurvey = [consentWarning] { return consentWarning->property("text").toString().contains(QStringLiteral("save the completed survey position")); };
    auto* const baseMode = panel.settings.settings->useFixedBasePosition();
    baseMode->setRawValue(static_cast<int>(BaseModeDefinition::Mode::BaseSurveyIn));
    QVERIFY(warnsOfSavedSurvey());
    baseMode->setRawValue(static_cast<int>(BaseModeDefinition::Mode::BaseFixed));
    QVERIFY(!warnsOfSavedSurvey());
    QVERIFY(consent->isEnabled());
    QVERIFY(QMetaObject::invokeMethod(consent, "click"));
    QVERIFY(QMetaObject::invokeMethod(connect, "click"));
    QCOMPARE(panel.receiver.workers.count(), 1);
    QCOMPARE(panel.receiver.worker()->type(), GPSType::automatic);
    QVERIFY(panel.receiver.worker()->capturedConfig().allowPersistentChanges);
    QVERIFY(!consent->property("checked").toBool());
    panel.receiver.gps.disconnectReceiver();

    RTKSettings* const settings = panel.settings.settings;
    settings->baseReceiverManufacturers()->setRawValue(gpsReceiverManufacturerForType(GPSType::ublox));
    QVERIFY(!consent->isVisible() && !consentWarning->isVisible());
    settings->baseReceiverManufacturers()->setRawValue(gpsReceiverManufacturerForType(GPSType::quectel));
    QVERIFY(consent->isVisible());
    QCOMPARE(consent->property("text").toString(), QStringLiteral("Allow flash save and restart"));
}

void GPSReceiverSettingsTest::_correctionConstellations()
{
    Panel panel(gpsReceiverManufacturerForType(GPSType::ublox));
    QVERIFY2(panel.create(), qPrintable(panel.engine.lastError()));
    auto* const settings = panel.settings.settings;
    auto* const field = panel.find("rtkCorrectionConstellations");
    auto* const options = panel.find("rtkConstellationOptions");
    QVERIFY(field && options && field->isVisible());
    const auto box = [options](const QString& name) -> QQuickItem* {
        for (auto* item : options->childItems()) {
            if (item->property("text").toString() == name) {
                return item;
            }
        }
        return nullptr;
    };
    auto* const gps = box(QStringLiteral("GPS"));
    auto* const qzss = box(QStringLiteral("QZSS"));
    QVERIFY(gps && qzss);
    QVERIFY(!gps->isEnabled() && gps->property("checked").toBool());
    QVERIFY(!qzss->isVisible());
    settings->baseReceiverManufacturers()->setRawValue(gpsReceiverManufacturerForType(GPSType::trimble));
    QVERIFY(qzss->isVisible());
    for (const auto& name : {QStringLiteral("GLONASS"), QStringLiteral("BeiDou"), QStringLiteral("QZSS")}) {
        auto* item = box(name);
        QVERIFY(item && item->isVisible() && item->property("checked").toBool());
        QVERIFY(QMetaObject::invokeMethod(item, "click"));
    }
    QCOMPARE(settings->baseCorrectionConstellations()->rawValue().toInt(), static_cast<int>(GPSCorrectionConstellation::Galileo));
    settings->baseReceiverManufacturers()->setRawValue(gpsReceiverManufacturerForType(GPSType::septentrio));
    QVERIFY(!field->isVisible());
    QVERIFY(panel.receiver.gps.connectReceiver());
    QCOMPARE(panel.receiver.worker()->capturedConfig().base.correctionConstellations, GPS_ALL_CORRECTION_CONSTELLATIONS);
    panel.receiver.gps.disconnectReceiver();
    panel.receiver.workers.finishRetired();
    settings->baseReceiverManufacturers()->setRawValue(gpsReceiverManufacturerForType(GPSType::ublox));
    QVERIFY(field->isVisible());
    QVERIFY(panel.receiver.gps.connectReceiver());
    QCOMPARE(panel.receiver.worker()->capturedConfig().base.correctionConstellations, GPSCorrectionConstellations(GPSCorrectionConstellation::Galileo));
    QVERIFY(!field->isEnabled());
}

void GPSReceiverSettingsTest::_correctionOutputWarning()
{
    using namespace std::chrono_literals;
    ManualScheduler scheduler;
    ScriptedGPSReceiver harness(&scheduler);
    auto config = receiverConfiguration();
    config.base.correctionConstellations = GPSCorrectionConstellation::Galileo;
    config.base.compactObservations = true;
    QVERIFY(connectOverTcp(harness.receiver, config));
    auto* worker = harness.workers.current();
    worker->ready();
    worker->survey({.valid = true});
    GPSTest::QmlEngine engine;
    auto status = createReceiverStatus(engine, &harness.receiver);
    QVERIFY2(status, qPrintable(engine.lastError()));
    auto* warning = status->findChild<QQuickItem*>(QStringLiteral("rtkCorrectionOutputWarning"));
    QVERIFY(warning && !warning->isVisible());
    for (uint32_t epoch : {1000U, 2000U}) {
        QVERIFY(scheduler.advanceBy(1s));
        for (uint16_t message : {1087, 1097, 1127}) {
            worker->rtcm(rtcmMsmFrame(message, 2, epoch), scheduler.nowMs());
        }
        harness.receiver.tick();
        QCOMPARE(warning->isVisible(), epoch == 2000);
    }
    const QString text = warning->property("text").toString();
    QVERIFY(warning->property("warning").toBool());
    QVERIFY(text.contains(QStringLiteral("GLONASS")) && text.contains(QStringLiteral("BeiDou")));
    QVERIFY(!text.contains(QStringLiteral("Galileo")));
    QVERIFY(text.contains(QStringLiteral("MSM7 observations with MSM4 selected")));
    QVERIFY(scheduler.advanceBy(5s));
    harness.receiver.tick();
    QVERIFY(!warning->isVisible());
}

void GPSReceiverSettingsTest::_correctionUse()
{
    using namespace std::chrono_literals;
    ManualScheduler scheduler;
    GPSCorrectionManager corrections(nullptr, &scheduler);
    ScriptedGPSReceiver harness(&scheduler, {.corrections = &corrections});
    auto config = receiverConfiguration(kPassiveManufacturer);
    config.sendCorrections = true;
    QVERIFY(connectOverTcp(harness.receiver, config));
    auto* worker = harness.workers.current();
    worker->ready();
    GPSTest::QmlEngine engine;
    auto status = createReceiverStatus(engine, &harness.receiver);
    QVERIFY2(status, qPrintable(engine.lastError()));
    auto* age = status->findChild<QQuickItem*>(QStringLiteral("gpsCorrectionAge"));
    auto* warning = status->findChild<QQuickItem*>(QStringLiteral("gpsCorrectionUseWarning"));
    QVERIFY(age && warning);
    const auto ntrip = corrections.openSource(GPSCorrectionSettings::Ntrip, QStringLiteral("caster"));
    bool accepting = false;
    connect(worker, &GPSReceiverWorker::correctionQueued, worker, [&](const QByteArray& frame) { worker->finishCorrection(frame.size(), accepting, scheduler.nowMs()); });
    // Reports a fix every second, while corrections arrive if @a sending.
    const auto run = [&](std::chrono::seconds duration, GPSFixQuality fix, std::optional<GPSCorrectionAge> correctionAge = std::nullopt, bool sending = true) {
        for (auto elapsed = 0s; elapsed < duration; elapsed += 1s) {
            QVERIFY(scheduler.advanceBy(1s));
            if (sending) {
                ntrip->submit(GPSTest::rtcmMessage(1005, 20), scheduler.nowMs());
            }
            auto report = fixReport(fix);
            report.navigation.timestampUs = scheduler.nowUs();
            report.navigation.correctionAge = correctionAge;
            worker->position(report);
        }
    };

    // A link rejecting every frame cannot tell us whether the receiver uses corrections.
    run(60s, GPSFixQuality::Fix3D);
    QVERIFY(harness.receiver.diagnostics().correctionsDropped > 0);
    QCOMPARE(harness.receiver.diagnostics().correctionsAccepted, 0);
    QVERIFY(!warning->isVisible());
    accepting = true;
    run(25s, GPSFixQuality::Fix3D);
    QVERIFY(harness.receiver.diagnostics().correctionsAccepted > 0);
    QVERIFY(!warning->isVisible());
    run(10s, GPSFixQuality::Fix3D);
    QVERIFY(warning->isVisible());
    QVERIFY(!age->isVisible());
    // A receiver may use corrections without reporting their age.
    run(1s, GPSFixQuality::RTKFloat);
    QVERIFY(!warning->isVisible());
    // An old age means that it stopped using them.
    run(35s, GPSFixQuality::RTKFixed, GPSCorrectionAge{45, 60});
    QVERIFY(warning->isVisible());
    // Without a position it cannot use them.
    run(1s, GPSFixQuality::NoFix);
    QVERIFY(!warning->isVisible());
    run(35s, GPSFixQuality::Fix3D);
    QVERIFY(warning->isVisible());
    run(11s, GPSFixQuality::Fix3D, std::nullopt, false);
    QVERIFY(!warning->isVisible());

    const std::pair<GPSCorrectionAge, QString> labels[] = {
        {GPSCorrectionAge::exactly(1.23), QStringLiteral("1.2 s")},
        {GPSCorrectionAge::exactly(12.3), QStringLiteral("12 s")},
        {{1, 2}, QStringLiteral("1–2 s")},
        {{120, std::numeric_limits<double>::infinity()}, QStringLiteral("over 120 s")},
    };
    for (const auto& [value, label] : labels) {
        run(1s, GPSFixQuality::RTKFixed, value);
        QVERIFY(age->isVisible());
        QCOMPARE(age->property("labelText").toString(), label);
    }
}

void GPSReceiverSettingsTest::_compactCorrectionsToggle()
{
    Panel panel(gpsReceiverManufacturerForType(GPSType::ublox));
    QVERIFY2(panel.create(), qPrintable(panel.engine.lastError()));
    auto* toggle = panel.find("rtkCompactRtcm");
    QVERIFY(toggle);
    RTKSettings* const settings = panel.settings.settings;
    QVERIFY(toggle->isVisible());
    QVERIFY(toggle->isEnabled());
    QVERIFY(QMetaObject::invokeMethod(toggle, "click"));
    QVERIFY(settings->compactRtcmCorrections()->rawValue().toBool());
    // Which families send compact corrections is the receiver presentation's; the toggle follows it.
    settings->baseReceiverManufacturers()->setRawValue(gpsReceiverManufacturerForType(GPSType::septentrio));
    QVERIFY(!toggle->isVisible());
    settings->baseReceiverManufacturers()->setRawValue(gpsReceiverManufacturerForType(GPSType::ublox));
    QVERIFY(toggle->isVisible());
    QVERIFY(panel.receiver.gps.connectReceiver());
    QVERIFY(panel.receiver.worker()->capturedConfig().base.compactObservations);
    QVERIFY(!toggle->isEnabled());
}

void GPSReceiverSettingsTest::_consentIsOneUse()
{
    Panel panel(gpsReceiverManufacturerForType(GPSType::quectel));
    QVERIFY2(panel.create(), qPrintable(panel.engine.lastError()));
    auto* consent = panel.find<QObject>("rtkPersistentChangesCheckBox");
    auto* connect = panel.find<QObject>("rtkConnectButton");
    QVERIFY(consent && connect);
    SettingsReceiver& receiver = panel.receiver;
    QVERIFY(!consent->property("checked").toBool());
    QVERIFY(QMetaObject::invokeMethod(consent, "click"));
    QVERIFY(consent->property("checked").toBool());
    QVERIFY(QMetaObject::invokeMethod(connect, "click"));
    QCOMPARE(receiver.workers.count(), 1);
    QVERIFY(receiver.worker()->capturedConfig().allowPersistentChanges);
    QVERIFY(!consent->property("checked").toBool());
    const auto failToOpen = [this, &receiver]() {
        expectLogMessage("GPS.Receiver.GPSReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("Failed to open")));
        receiver.worker()->fail(GPSConnectionError::OpenFailed);
        verifyExpectedLogMessage();
        receiver.workers.finishRetired();
    };
    // A failed attempt uses up its consent.
    failToOpen();
    QVERIFY(!receiver.gps.hasReceiver());
    QVERIFY(QMetaObject::invokeMethod(connect, "click"));
    QCOMPARE(receiver.workers.count(), 2);
    QVERIFY(!receiver.worker()->capturedConfig().allowPersistentChanges);
    failToOpen();
    QVERIFY(!receiver.gps.hasReceiver());

    // Which settings withdraw the permission is GPSSettingsBindingsTest's; the checkbox follows the receiver.
    RTKSettings* const settings = panel.settings.settings;
    QVERIFY(QMetaObject::invokeMethod(consent, "click"));
    QVERIFY(consent->property("checked").toBool());
    settings->serialDevice()->setRawValue(QStringLiteral("/test/other"));
    QVERIFY(!consent->property("checked").toBool());
    settings->baseReceiverManufacturers()->setRawValue(gpsReceiverManufacturerForType(GPSType::unicore));
    QVERIFY(!consent->property("visible").toBool());
    settings->baseReceiverManufacturers()->setRawValue(gpsReceiverManufacturerForType(GPSType::quectel));
    QVERIFY(QMetaObject::invokeMethod(consent, "click"));
    QVERIFY(receiver.gps.connectReceiver());
    QVERIFY(!consent->property("checked").toBool());
    QVERIFY(!consent->property("enabled").toBool());
    QVERIFY(QMetaObject::invokeMethod(connect, "click"));
    QVERIFY(!receiver.gps.hasReceiver());
    QVERIFY(!consent->property("checked").toBool());
    // Leaving the panel withdraws a permission given for the configuration it showed.
    QVERIFY(QMetaObject::invokeMethod(consent, "click"));
    QVERIFY(receiver.gps.persistentChangesAllowed());
    panel.item.reset();
    QVERIFY(!receiver.gps.persistentChangesAllowed());
}

void GPSReceiverSettingsTest::_warningWidth_data()
{
    QTest::addColumn<int>("width");
    QTest::addColumn<bool>("longText");
    for (const int width : {320, 1200}) {
        QTest::addRow("width-%d", width) << width << false;
        QTest::addRow("translated-width-%d", width) << width << true;
    }
}

void GPSReceiverSettingsTest::_warningWidth()
{
    QFETCH(int, width);
    QFETCH(bool, longText);
    GPSTest::QmlWindowFixture window(width, 800);
    Panel panel(gpsReceiverManufacturerForType(GPSType::quectel));
    QVERIFY2(panel.create(), qPrintable(panel.engine.lastError()));
    auto* item = qobject_cast<QQuickItem*>(panel.item.get());
    QVERIFY(item);
    item->setParentItem(window.contentItem());
    item->setWidth(width);
    QVERIFY(window.show());
    auto* warning = panel.find("rtkPersistentConsentWarning");
    QVERIFY(warning);
    if (longText) {
        const QString translated = QStringLiteral(
            "Empfänger-Konfiguration und dauerhafte Speicherung benötigen Ihre ausdrückliche "
            "Zustimmung. Änderungen können trotz fehlgeschlagener Verbindung gespeichert bleiben. ");
        QVERIFY(warning->setProperty("text", translated.repeated(4)));
    }
    // Text changes its content height before the enclosing layout's next polish.
    QTRY_VERIFY_WITH_TIMEOUT(
        warning->width() > 0 && warning->property("lineCount").toInt() > 1 && warning->height() >= warning->property("contentHeight").toDouble(), TestTimeout::mediumMs());
    const auto bounds = warning->mapRectToItem(item, warning->boundingRect());
    QVERIFY2(bounds.left() >= 0 && bounds.right() <= item->width() + 1,
             qPrintable(QStringLiteral("text bounds %1..%2, panel width %3").arg(bounds.left()).arg(bounds.right()).arg(item->width())));
    QVERIFY(item->implicitWidth() < 1200);

    // The action stays above the settings, which run longer than the window.
    auto* connect = panel.find("rtkConnectButton");
    auto* role = panel.find("rtkReceiverRole");
    QVERIFY(connect && role);
    QVERIFY(connect->mapToItem(item, QPointF()).y() < role->mapToItem(item, QPointF()).y());
}

void GPSReceiverSettingsTest::_serialSelectionTracksFacts()
{
#ifdef QGC_NO_SERIAL_LINK
    QSKIP("Serial selection requires serial link support");
#endif
    Panel panel(gpsReceiverManufacturerForType(GPSType::ublox));
    QVERIFY2(panel.create(), qPrintable(panel.engine.lastError()));
    auto* device = panel.find<QObject>("rtkSerialDevice");
    auto* baud = panel.find<QObject>("rtkSerialBaudRate");
    auto* custom = panel.find<QObject>("rtkCustomBaudRate");
    QVERIFY(device && baud && custom);
    RTKSettings* const settings = panel.settings.settings;
    GPSReceiver& receiver = panel.receiver.gps;
    // The picker shows the labels of the receiver's serial port entries, which GPSReceiverTest::_serialPortEntries
    // covers, and stores their paths.
    QCOMPARE(device->property("currentText").toString(), QStringLiteral("/test/receiver"));
    QCOMPARE(baud->property("currentText").toString(), QStringLiteral("115200"));
    settings->serialDevice()->setRawValue(QStringLiteral("/test/missing"));
    QVERIFY(device->property("currentText").toString().contains(QStringLiteral("/test/missing")));
    QVERIFY(device->property("currentText").toString().contains(QStringLiteral("unavailable")));
    const QString label = QStringLiteral("Receiver – /test/missing");
    QVERIFY(panel.item->setProperty("serialPorts", portEntries(QStringLiteral("/test/missing"), label)));
    QCOMPARE(device->property("currentText").toString(), label);
    // With Connect automatically on, a configured base can leave the device to USB discovery.
    const QString anyReceiver = QCoreApplication::translate("GPSReceiverSettings", "Any RTK receiver on USB");
    panel.settings.autoConnect->setRawValue(true);
    QVERIFY(QMetaObject::invokeMethod(device, "activated", Q_ARG(int, 0)));
    QVERIFY(settings->serialDevice()->rawValue().toString().isEmpty());
    QCOMPARE(device->property("currentText").toString(), anyReceiver);
    panel.settings.autoConnect->setRawValue(false);
    QVERIFY(QMetaObject::invokeMethod(device, "activated", Q_ARG(int, 0)));
    QCOMPARE(settings->serialDevice()->rawValue().toString(), QStringLiteral("/test/missing"));
    settings->serialBaudRate()->setRawValue(123457);
    QVERIFY(custom->property("visible").toBool());
    QCOMPARE(custom->property("text").toString(), QStringLiteral("123457"));
    settings->serialBaudRate()->setRawValue(230400);
    QVERIFY(!custom->property("visible").toBool());
    QCOMPARE(baud->property("currentText").toString(), QStringLiteral("230400"));
    QVERIFY(QMetaObject::invokeMethod(baud, "activated", Q_ARG(int, 3)));
    QVERIFY(custom->property("visible").toBool());
    QVERIFY(custom->setProperty("text", QStringLiteral("250000")));
    QVERIFY(QMetaObject::invokeMethod(custom, "_onEditingFinished"));
    QCOMPARE(settings->serialBaudRate()->rawValue().toInt(), 250000);
    QVERIFY(QMetaObject::invokeMethod(baud, "activated", Q_ARG(int, 0)));
    QCOMPARE(settings->serialBaudRate()->rawValue().toInt(), 0);
    QCOMPARE(baud->property("currentText").toString(), QCoreApplication::translate("GPSReceiverSerialPort", "Auto"));
    // A passive receiver's rate is found by listening, so Auto stays selected for that role.
    settings->receiverRole()->setRawValue(RTKSettings::Passive);
    QVERIFY(!custom->property("visible").toBool());
    QCOMPARE(baud->property("currentText").toString(), QCoreApplication::translate("GPSReceiverSerialPort", "Auto"));
    settings->receiverRole()->setRawValue(RTKSettings::ConfiguredBase);
    settings->serialBaudRate()->setRawValue(230400);
    QVERIFY(receiver.connectReceiver());
    QCOMPARE(receiver.activeEndpoint(), QStringLiteral("/test/missing"));
    QCOMPARE(panel.receiver.worker()->capturedConfig().baudRate, 230400u);
    QVERIFY(!device->property("enabled").toBool());
    QVERIFY(!baud->property("enabled").toBool());
    QVERIFY(!custom->property("enabled").toBool());
}

void GPSReceiverSettingsTest::_horizontalAccuracyLabel()
{
    Fact* const units = SettingsManager::instance()->unitsSettings()->horizontalDistanceUnits();
    units->setRawValue(UnitsSettings::HorizontalDistanceUnitsMeters);
    GPSTest::QmlEngine engine;
    std::unique_ptr<QObject> panel = engine.create(GPSTest::sourceQmlUrl(QStringLiteral("GPS/Qml/Receiver/GcsPositionStatus.qml")),
                                                   {{QStringLiteral("gcsPosition"), QVariant::fromValue(QGeoCoordinate(47.0, 8.0))}, {QStringLiteral("horizontalAccuracy"), 5.1}});
    QVERIFY2(panel, qPrintable(engine.lastError()));
    auto* accuracy = panel->findChild<QObject*>(QStringLiteral("gcsHorizontalAccuracy"));
    QVERIFY(accuracy);
    QVERIFY(accuracy->property("visible").toBool());
    QCOMPARE(accuracy->property("label").toString(), QStringLiteral("Horizontal accuracy"));
    QCOMPARE(accuracy->property("labelText").toString(), QStringLiteral("5.10 m"));
    QVERIFY(panel->setProperty("horizontalAccuracy", 0.014));
    QCOMPARE(accuracy->property("labelText").toString(), QStringLiteral("0.01 m"));
    // The accuracy follows the application's distance units.
    units->setRawValue(UnitsSettings::HorizontalDistanceUnitsFeet);
    QVERIFY(panel->setProperty("horizontalAccuracy", 5.1));
    QCOMPARE(accuracy->property("labelText").toString(), QStringLiteral("16.73 ft"));
    // An unknown accuracy is not shown.
    QVERIFY(panel->setProperty("horizontalAccuracy", qInf()));
    QVERIFY(!accuracy->property("visible").toBool());
    // This device reports no satellites.
    auto* satellites = panel->findChild<QObject*>(QStringLiteral("gcsPositionSatellites"));
    QVERIFY(satellites);
    QVERIFY(!satellites->property("visible").toBool());

    // A receiver's own status can show its satellites instead.
    ManualScheduler scheduler;
    GPSSourceHealth receiver(nullptr, &scheduler);
    const GPSTest::ScopedPositionSource binding(*GPSManager::instance()->positionManager(), receiver);
    receiver.updateSatellites({.inView = 12, .used = 7});
    QVERIFY(satellites->property("visible").toBool());
    QVERIFY(panel->setProperty("receiversShownElsewhere", true));
    QVERIFY(!satellites->property("visible").toBool());

    // Its antennas' heading can be corrected for how they are mounted.
    auto* heading = panel->findChild<QObject*>(QStringLiteral("gcsHeading"));
    auto* offset = panel->findChild<QObject*>(QStringLiteral("gcsHeadingOffset"));
    QVERIFY(heading);
    QVERIFY(offset);
    QVERIFY(!heading->property("visible").toBool());
    QVERIFY(!offset->property("visible").toBool());
    GPSNavigationValues navigation{.fixType = GPSFixQuality::RTKFixed, .latitudeDegrees = 47, .longitudeDegrees = 8, .horizontalAccuracyMeters = 0.01f, .headingDegrees = 123.44};
    receiver.updateObservation(GPSObservation::fromNavigation(navigation, scheduler.nowUs()));
    QCOMPARE(heading->property("labelText").toString(), QStringLiteral("123.4° (GNSS antennas)"));
    QVERIFY(heading->property("visible").toBool());
    QVERIFY(offset->property("visible").toBool());
}

void GPSReceiverSettingsTest::_recordsReceiverData()
{
    ManualScheduler scheduler;
    ScriptedGPSReceiver scripted(&scheduler);
    GPSReceiver& receiver = scripted.receiver;
    auto configuration = receiverConfiguration(kPassiveManufacturer);
    useTcp(configuration);
    receiver.setConfiguration(configuration);
    QVERIFY(receiver.connectReceiver());

    GPSTest::QmlWindowFixture window;
    GPSTest::QmlEngine engine;
    auto panel = createReceiverStatus(engine, &receiver);
    QVERIFY2(panel, qPrintable(engine.lastError()));
    auto* root = qobject_cast<QQuickItem*>(panel.get());
    QVERIFY(root);
    root->setParentItem(window.contentItem());
    auto* show = panel->findChild<QQuickItem*>(QStringLiteral("gpsShowConnectionDetails"));
    auto* start = panel->findChild<QQuickItem*>(QStringLiteral("gpsStartRecording"));
    auto* stop = panel->findChild<QQuickItem*>(QStringLiteral("gpsStopRecording"));
    auto* recording = panel->findChild<QQuickItem*>(QStringLiteral("gpsRecording"));
    auto* saved = panel->findChild<QQuickItem*>(QStringLiteral("gpsRecordingSaved"));
    QVERIFY(show && start && stop && recording && saved);
    QVERIFY(!stop->isVisible() && !recording->isVisible());
    QVERIFY(show->setProperty("checked", true));
    QVERIFY(start->isVisible());
    QVERIFY(!saved->isVisible());

    QVERIFY(QMetaObject::invokeMethod(start, "click"));
    const GPSReceiverRecorder* const recorder = receiver.recorder();
    const QString path = recorder->filePath();
    const auto removeRecording = qScopeGuard([&path]() { (void) QFile::remove(path); });
    QVERIFY(recorder->active());
    QCOMPARE(QFileInfo(path).absolutePath(), QFileInfo(SettingsManager::instance()->appSettings()->logSavePath()).absoluteFilePath());
    QVERIFY(!start->isVisible());

    // A recording can be seen and stopped without the details.
    QVERIFY(show->setProperty("checked", false));
    QVERIFY(recording->isVisible());
    QVERIFY(recording->property("text").toString().contains(path));
    QVERIFY(QMetaObject::invokeMethod(stop, "click"));
    QVERIFY(!recorder->active());
    QVERIFY(!recording->isVisible() && !stop->isVisible());
    QVERIFY(show->setProperty("checked", true));
    QVERIFY(saved->isVisible());
    QVERIFY(saved->property("text").toString().contains(path));
}

UT_REGISTER_TEST(GPSReceiverSettingsTest)
