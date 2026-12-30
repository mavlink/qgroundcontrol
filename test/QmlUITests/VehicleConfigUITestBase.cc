#include "VehicleConfigUITestBase.h"

#include <algorithm>
#include <functional>

#include <QtCore/QDeadlineTimer>
#include <QtCore/QLocale>
#include <QtCore/QPointer>
#include <QtCore/QRegularExpression>
#include <QtCore/QScopeGuard>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

#include "AppSettings.h"
#include "AutoPilotPlugin.h"
#include "Fact.h"
#include "Fixtures/VehicleTime.h"
#include "MockLink.h"
#include "MultiVehicleManager.h"
#include "ParameterManager.h"
#include "QGCApplication.h"
#include "SettingsManager.h"
#include "Vehicle.h"
#include "VehicleComponent.h"

namespace {

/// Returns true if the item tree (including \a item itself) contains at least
/// one visible text, control or image item with a non-zero size. Layout
/// containers report a size even when all their children are hidden, so only
/// leaf content items count.
bool hasVisibleContent(QQuickItem* item)
{
    if (!item->isVisible()) {
        return false;
    }
    if ((item->width() > 0) && (item->height() > 0) && (item->inherits("QQuickText") || item->inherits("QQuickControl") || item->inherits("QQuickImageBase"))) {
        return true;
    }
    const QList<QQuickItem*> children = item->childItems();
    for (QQuickItem* child : children) {
        if (hasVisibleContent(child)) {
            return true;
        }
    }
    return false;
}

}  // namespace

void VehicleConfigUITestBase::navigateToConfigureView()
{
    QVERIFY(widenWindowForSidebar());
    QVERIFY2(clickToolSelectDropdownButton(QStringLiteral("toolbar_viewConfigure")), "Failed to navigate to Configure view");
    QTest::qWait(_viewDelay);

    QVERIFY2(findVisibleItem(_rootItem, QStringLiteral("vehicleConfig_root")), "vehicleConfig_root not found after navigating to Configure");
}

QQuickItem* VehicleConfigUITestBase::clickSidebarButton(const QString& objectName)
{
    QQuickItem* btn = findVisibleItem(_rootItem, objectName);
    if (!btn) {
        QTest::qFail(qPrintable(QStringLiteral("Sidebar button not found: %1").arg(objectName)), __FILE__, __LINE__);
        return nullptr;
    }

    scrollIntoView(btn, QStringLiteral("vehicleConfig_sidebarFlickable"));
    const QPointF center = btn->mapToScene(QPointF(btn->width() / 2, btn->height() / 2));
    QTest::mouseClick(_window, Qt::LeftButton, Qt::NoModifier, center.toPoint());
    QTest::qWait(_pageDelay);

    return btn;
}

QQuickItem* VehicleConfigUITestBase::openComponentPage(const QString& buttonObjectName)
{
    navigateToConfigureView();
    return QTest::currentTestFailed() ? nullptr : clickSidebarButton(buttonObjectName);
}

void VehicleConfigUITestBase::resetParamsToFirmwareDefaults(Vehicle* vehicle, const QString& sentinelParamName)
{
    ParameterManager* mgr = vehicle->parameterManager();

    // The sentinel parameter is non-default in the MockLink params file but
    // defaults to 0 in the parameter metadata, so it signals the refresh completing
    Fact* sentinelFact = mgr->getParameter(ParameterManager::defaultComponentId, sentinelParamName);
    QVERIFY2(sentinelFact, qPrintable(QStringLiteral("%1 fact not found").arg(sentinelParamName)));
    QVERIFY2(sentinelFact->rawValue().toInt() != 0, qPrintable(QStringLiteral("%1 already at default before reset").arg(sentinelParamName)));

    // Sends MAV_CMD_PREFLIGHT_STORAGE param1=2 which MockLink handles by resetting
    // its parameters to the metadata defaults
    mgr->resetAllParametersToDefaults();
    mgr->refreshAllParameters();

    QVERIFY2(QTest::qWaitFor([&] { return sentinelFact->rawValue().toInt() == 0; }, TestTimeout::longMs()), "Parameters never refreshed to firmware defaults");
}

void VehicleConfigUITestBase::resetAPMParamsToUncalibrated(Vehicle* vehicle)
{
    ParameterManager* mgr = vehicle->parameterManager();

    QVERIFY2(mgr->parameterExists(ParameterManager::defaultComponentId, QStringLiteral("COMPASS_OFS_X")), "COMPASS_OFS_X parameter not found");
    Fact* compassOfs = mgr->getParameter(ParameterManager::defaultComponentId, QStringLiteral("COMPASS_OFS_X"));
    QVERIFY2(compassOfs, "COMPASS_OFS_X fact not found");

    // Sends MAV_CMD_PREFLIGHT_STORAGE param1=2 which MockLink's APM branch handles by resetting
    // its parameters to the firmware defaults, with the compass and accel offsets at 0.
    mgr->resetAllParametersToDefaults();
    mgr->refreshAllParameters();

    QVERIFY2(QTest::qWaitFor([&] { return qFuzzyIsNull(compassOfs->rawValue().toFloat()); }, TestTimeout::longMs()), "COMPASS_OFS_X never refreshed to 0 after APM param reset");
}

void VehicleConfigUITestBase::clickThroughAllComponents(Vehicle* vehicle, const QString& vehicleName)
{
    const QString prefix = vehicleName.isEmpty() ? QString() : (vehicleName + QStringLiteral(": "));

    const QVariantList components = vehicle->autopilotPlugin()->vehicleComponents();
    QVERIFY2(!components.isEmpty(), qPrintable(QStringLiteral("%1No vehicle components found").arg(prefix)));

    QStringList sections;
    for (const QVariant& compVariant : components) {
        auto* comp = compVariant.value<VehicleComponent*>();
        if (!comp) {
            continue;
        }

        const QString section = comp->section();
        if (sections.isEmpty() || (sections.last() != section)) {
            QVERIFY2(!sections.contains(section), qPrintable(QStringLiteral("%1%2 is apart from the rest of section %3").arg(prefix, comp->name(), section)));
            sections.append(section);
        }

        // Match the objectName set in VehicleConfigView.qml:
        // "vehicleConfig_comp_" + compName.replace(/ /g, "")
        const QString cleanName = QString(comp->name()).remove(QLatin1Char(' '));
        const QString buttonName = QStringLiteral("vehicleConfig_comp_") + cleanName;

        // VehicleConfigView.qml _componentVisible(): components without a setup page are hidden
        if (comp->setupSource().isEmpty()) {
            continue;
        }

        QQuickItem* btn = findVisibleItem(_rootItem, buttonName);
        QVERIFY2(btn, qPrintable(QStringLiteral("%1Sidebar button %2 not visible").arg(prefix, buttonName)));
        // The headings keep the language the sidebar was created in, so look one up by position rather than by name
        const QList<QQuickItem*> sectionItems = btn->parentItem()->childItems();
        const bool headingVisible = std::any_of(sectionItems.cbegin(), sectionItems.cend(), [](const QQuickItem* item) {
            return item->isVisible() && item->objectName().startsWith(QStringLiteral("vehicleConfig_section_"));
        });
        QVERIFY2(headingVisible, qPrintable(QStringLiteral("%1No section heading above %2").arg(prefix, buttonName)));

        QVERIFY_NO_FAILURE(clickSidebarButton(buttonName));

        QQuickItem* loader = findVisibleItem(_rootItem, QStringLiteral("vehicleConfig_panelLoader"));
        QVERIFY2(loader, qPrintable(QStringLiteral("%1vehicleConfig_panelLoader not found after clicking %2").arg(prefix, comp->name())));
        QVERIFY2(loader->property("item").value<QQuickItem*>() != nullptr, qPrintable(QStringLiteral("%1Panel loader has no item after clicking %2").arg(prefix, comp->name())));

        QVERIFY_NO_FAILURE(verifyPanelContentVisible(prefix + comp->name()));
    }
}

void VehicleConfigUITestBase::verifyPanelContentVisible(const QString& context)
{
    QQuickItem* loader = findVisibleItem(_rootItem, QStringLiteral("vehicleConfig_panelLoader"));
    QVERIFY2(loader, qPrintable(context + QStringLiteral(": vehicleConfig_panelLoader not found")));

    QQuickItem* panel = loader->property("item").value<QQuickItem*>();
    QVERIFY2(panel, qPrintable(context + QStringLiteral(": panel loader has no item")));

    // For SetupPage-based panels check the page content, not the SetupPage
    // chrome (title/description) which renders even when the content is blank
    QQuickItem* target = panel;
    if (QQuickItem* contentLoader = panel->findChild<QQuickItem*>(QStringLiteral("setupPage_contentLoader"))) {
        QQuickItem* contentItem = contentLoader->property("item").value<QQuickItem*>();
        QVERIFY2(contentItem, qPrintable(context + QStringLiteral(": setup page content loader has no item")));
        target = contentItem;
    }

    QVERIFY2(QTest::qWaitFor([&] { return hasVisibleContent(target); }, TestTimeout::mediumMs()),
             qPrintable(context + QStringLiteral(": page loaded but renders no visible content (blank page)")));
}

void VehicleConfigUITestBase::clickThroughAllComponentsAllLocales(Vehicle* vehicle, const QString& vehicleName)
{
    Fact* languageFact = SettingsManager::instance()->appSettings()->qLocaleLanguage();
    const QVariant savedLanguage = languageFact->rawValue();

    // A mid-test failure must not leak the language setting into later tests
    auto restoreLanguage = qScopeGuard([this, languageFact, savedLanguage] {
        if (languageFact->rawValue() == savedLanguage) {
            return;
        }
        qgcApp()->resetRebootMessageDebounce();
        languageFact->setRawValue(savedLanguage);
        (void) acceptDialog();
    });

    // Translations may not exist for the machine's system locale (e.g. "C" on CI)
    ignoreLogMessage("API.QGCApplication", QtWarningMsg, QRegularExpression(QStringLiteral("Qt lib localization for .* is not present")));
    ignoreLogMessage("API.QGCApplication", QtWarningMsg, QRegularExpression(QStringLiteral("Error loading source localization for .*")));
    ignoreLogMessage("API.QGCApplication", QtWarningMsg, QRegularExpression(QStringLiteral("Error loading json localization for .*")));

    // Fact announces the restart before the new language loads, so the notice is worded in the language
    // in effect when the setting changes: match its current translation, not the English source
    const auto expectRestartNotice = [this] { expectAppMessage(QRegularExpression(QRegularExpression::escape(Fact::tr("Restart application for changes to take effect.")))); };

    // The stored locale is machine-dependent: force English so the first pass and
    // the anchor text capture are actually English.
    // Language is a reboot-required setting: each change announces a restart via
    // an app message dialog which must be dismissed before clicking the UI.
    if (languageFact->rawValue().toInt() != QLocale::English) {
        expectRestartNotice();
        languageFact->setRawValue(QLocale::English);
        QVERIFY2(acceptDialog(), "Restart-required dialog never shown after switching language to English");
        QVERIFY_NO_FAILURE(verifyExpectedLogMessage());
    }

    QVERIFY_NO_FAILURE(clickThroughAllComponents(vehicle, vehicleName));

    // Language anchor: capture live English text so the switch can be verified
    // to actually retranslate the UI (not just flip the setting)
    QVERIFY_NO_FAILURE(clickSidebarButton(QStringLiteral("vehicleConfig_comp_Sensors")));
    QPointer<QQuickItem> anchor = findVisibleItem(_rootItem, languageAnchorObjectName());
    QVERIFY2(anchor, "Language anchor not found");
    const QString englishAnchorText = anchor->property("text").toString();

    qgcApp()->resetRebootMessageDebounce();
    expectRestartNotice();
    languageFact->setRawValue(QLocale::Chinese);
    QVERIFY2(acceptDialog(), "Restart-required dialog never shown after switching language to Chinese");
    QVERIFY_NO_FAILURE(verifyExpectedLogMessage());

    QVERIFY2(anchor, "Language anchor destroyed during language switch");
    QVERIFY2(QTest::qWaitFor([&] { return anchor && (anchor->property("text").toString() != englishAnchorText); }, TestTimeout::mediumMs()),
             qPrintable(QStringLiteral("UI text did not change after switching to Chinese (still '%1')").arg(englishAnchorText)));

    const QString zhPrefix = vehicleName.isEmpty() ? QStringLiteral("zh_CN") : vehicleName + QStringLiteral(" zh_CN");
    QVERIFY_NO_FAILURE(clickThroughAllComponents(vehicle, zhPrefix));

    // No restore needed when the saved language was already Chinese (no change, no dialog)
    if (languageFact->rawValue() != savedLanguage) {
        // showRebootAppMessage() debounces repeats: reset so the restore change shows its own dialog
        qgcApp()->resetRebootMessageDebounce();
        expectRestartNotice();
        languageFact->setRawValue(savedLanguage);
        QVERIFY2(acceptDialog(), "Restart-required dialog never shown after restoring language");
        verifyExpectedLogMessage();
    }

    // The saved language may itself be non-English, so only verify retranslation
    // back to the English anchor when it renders English
    if (savedLanguage.toInt() == QLocale::English) {
        QPointer<QQuickItem> restoredAnchor = findVisibleItem(_rootItem, languageAnchorObjectName());
        if (restoredAnchor) {
            QVERIFY2(QTest::qWaitFor([&] { return restoredAnchor && (restoredAnchor->property("text").toString() == englishAnchorText); }, TestTimeout::mediumMs()),
                     "UI text did not return to English after restoring language");
        }
    }
}

QString VehicleConfigUITestBase::languageAnchorObjectName() const
{
    return QStringLiteral("sensorsSetup_calibrateCompass");
}

void VehicleConfigUITestBase::waitForParameterUpdates(Vehicle* vehicle)
{
    QVERIFY(vehicle);
    const QPointer<ParameterManager> manager = vehicle->parameterManager();
    QVERIFY(manager);
    if (manager->pendingUpdates()) {
        QSignalSpy updatesFinished(manager, &ParameterManager::parameterUpdatesFinished);
        QVERIFY_SIGNAL_WAIT(updatesFinished, TestTimeout::longMs());
        QVERIFY(manager && !manager->pendingUpdates());
    }
}

void VehicleConfigUITestBase::navigateToAPMSensorsPage()
{
    QVERIFY_NO_FAILURE(navigateToConfigureView());

    QQuickItem* sensorsBtn = clickSidebarButton(QStringLiteral("vehicleConfig_comp_Sensors"));
    QVERIFY_NO_FAILURE();

    // The Sensors component has no sub-sections on APM; clicking the button opens the page.
    // The Accelerometer indicator button must appear.
    QVERIFY2(findVisibleItem(_rootItem, QStringLiteral("sensorsSetup_calibrateAccel")), "sensorsSetup_calibrateAccel not found after opening Sensors page");
    QVERIFY2(findVisibleItem(_rootItem, QStringLiteral("sensorsSetup_calibrateCompass")), "sensorsSetup_calibrateCompass not found after opening Sensors page");
    Q_UNUSED(sensorsBtn);
}

void VehicleConfigUITestBase::verifyAPMCalIndicators(bool compassGreen, bool accelGreen, const char* context)
{
    struct Check
    {
        const char* name;
        bool expectedGreen;
    };
    const Check checks[] = {
        {"sensorsSetup_calibrateCompass", compassGreen},
        {"sensorsSetup_calibrateAccel", accelGreen},
    };

    for (const Check& c : checks) {
        QPointer<QQuickItem> btn = findVisibleItem(_rootItem, QLatin1String(c.name));
        QVERIFY2(btn, qPrintable(QStringLiteral("Button not found (%1): %2").arg(QLatin1String(context), QLatin1String(c.name))));
        (void) QTest::qWaitFor([&] { return btn && (btn->property("indicatorGreen").toBool() == c.expectedGreen); }, TestTimeout::mediumMs());
        QVERIFY2(btn, qPrintable(QStringLiteral("Button destroyed while waiting (%1): %2").arg(QLatin1String(context), QLatin1String(c.name))));
        QVERIFY2(btn->property("indicatorGreen").toBool() == c.expectedGreen,
                 qPrintable(QStringLiteral("indicatorGreen is %1, expected %2 (%3): %4")
                                .arg(btn->property("indicatorGreen").toBool())
                                .arg(c.expectedGreen)
                                .arg(QLatin1String(context), QLatin1String(c.name))));
    }
}

void VehicleConfigUITestBase::runAPMFullAccelCal(MockLink& link)
{
    link.enableManualCalibration();
    // APM requires accel cal before compass can be run.
    // Click Accelerometer button → orientation dialog opens → accept (full cal, not simple).
    QVERIFY2(clickButton(QStringLiteral("sensorsSetup_calibrateAccel")), "Failed to click Accelerometer button");

    // Accept the orientation/pre-cal dialog (do NOT check the Simple checkbox)
    QVERIFY2(findVisibleItem(_rootItem, QStringLiteral("popupDialog_acceptButton")), "Pre-accel-cal dialog accept button not found");
    QVERIFY2(clickButton(QStringLiteral("popupDialog_acceptButton")), "Failed to accept pre-accel-cal dialog");

    TestFixtures::advanceCalibration(link);

    // LEVEL, LEFT, RIGHT, NOSEDOWN, NOSEUP, BACK in the firmware's order.
    struct PoseInfo
    {
        const char* sideObjectName;
    };
    static constexpr PoseInfo kPoses[] = {
        {"sensorsCal_downSide"}, {"sensorsCal_leftSide"}, {"sensorsCal_rightSide"}, {"sensorsCal_noseDownSide"}, {"sensorsCal_tailDownSide"}, {"sensorsCal_upsideDownSide"},
    };

    const QDeadlineTimer deadline(TestTimeout::longDuration());
    const auto remainingMs = [&deadline] { return static_cast<int>(deadline.remainingTime()); };
    for (const PoseInfo& pose : kPoses) {
        // Wait for the orientation cal area to show (controller.showOrientationCalArea = true)
        // and this side to be InProgress (calState == VehicleRotationCal.CalState.InProgress == 2)
        QPointer<QQuickItem> sideItem = findVisibleItem(_rootItem, QLatin1String(pose.sideObjectName), remainingMs());
        QVERIFY2(sideItem, qPrintable(QStringLiteral("Side indicator not visible: %1").arg(QLatin1String(pose.sideObjectName))));

        // calState InProgress == 2 (VehicleRotationCal.CalState enum)
        QVERIFY2(QTest::qWaitFor([&] { return sideItem && (sideItem->property("calState").toInt() == 2); }, remainingMs()),
                 qPrintable(QStringLiteral("Side never went InProgress: %1").arg(QLatin1String(pose.sideObjectName))));

        // Click Next — sends COMMAND_ACK back to MockLink to advance to next pose.
        // The controller enables the Next button when it receives the ACCELCAL_VEHICLE_POS message,
        // which happens on the same tick as the side going InProgress, so wait briefly for it.
        QPointer<QQuickItem> nextBtn = findVisibleItem(_rootItem, QStringLiteral("sensorsSetup_nextButton"));
        QVERIFY2(nextBtn, "Next button not found");
        QVERIFY2(QTest::qWaitFor([&] { return nextBtn && nextBtn->property("enabled").toBool(); }, TestTimeout::mediumMs()),
                 qPrintable(QStringLiteral("Next button not enabled for side: %1").arg(QLatin1String(pose.sideObjectName))));
        QVERIFY2(clickButton(QStringLiteral("sensorsSetup_nextButton")), "Failed to click Next button");
        TestFixtures::advanceCalibration(link);
    }

    // After the last pose MockLink sends ACCELCAL_VEHICLE_POS_SUCCESS → _stopCalibration(Success)
    // Progress bar goes to 1.0 and the cal area closes
    QPointer<QQuickItem> progressBar = findVisibleItem(_rootItem, QStringLiteral("sensorsSetup_progressBar"));
    QVERIFY2(progressBar, "Progress bar not found during accel cal");
    QVERIFY2(QTest::qWaitFor([&] { return progressBar && qFuzzyCompare(progressBar->property("value").toDouble(), 1.0); }, remainingMs()),
             "Progress bar never reached 1.0 after accel cal success");

    // Accel cal completion must show the generic post-calibration dialog
    // (postCalibrationDialog), NOT the compass results dialog with fitness bars
    // (postOnboardCompassCalibrationDialog).  Dismiss it so the sensors page is
    // unblocked before callers proceed.
    QVERIFY2(findVisibleItem(_rootItem, QStringLiteral("postCalibrationDialog")), "Post-accel-cal dialog not shown");
    QVERIFY2(!_rootItem->findChild<QQuickItem*>(QStringLiteral("postOnboardCompassCalibrationDialog")), "Compass results dialog incorrectly shown after accel cal");
    Vehicle* const vehicle = MultiVehicleManager::instance()->activeVehicle();
    QVERIFY(vehicle);
    QVERIFY2(vehicle->rebootRequired(), "Accel calibration did not latch rebootRequired");
    QVERIFY2(clickButton(QStringLiteral("popupDialog_acceptButton")), "Failed to dismiss post-accel-cal dialog");
}

void VehicleConfigUITestBase::startAPMCompassCal(MockLink& link)
{
    link.enableManualCalibration();
    QVERIFY2(clickButton(QStringLiteral("sensorsSetup_calibrateCompass")), "Failed to click Compass button");

    // Orientation dialog opens → accept to start MAV_CMD_DO_START_MAG_CAL
    QVERIFY2(findVisibleItem(_rootItem, QStringLiteral("popupDialog_acceptButton")), "Pre-compass-cal dialog accept button not found");
    QVERIFY2(clickButton(QStringLiteral("popupDialog_acceptButton")), "Failed to accept pre-compass-cal dialog");

    // The controller sends START only after the vehicle has acknowledged CANCEL.
    QVERIFY_TRUE_WAIT(link.receivedMavCommandCount(MAV_CMD_DO_START_MAG_CAL) == 1, TestTimeout::mediumMs());
    TestFixtures::advanceCalibration(link, 2);  // 0% and 10%
    QPointer<QQuickItem> progressBar = findVisibleItem(_rootItem, QStringLiteral("sensorsSetup_progressBar"));
    QVERIFY(progressBar);
    QVERIFY_TRUE_WAIT(progressBar && (progressBar->property("value").toDouble() > 0.0) && (progressBar->property("value").toDouble() < 1.0), TestTimeout::mediumMs());
}

void VehicleConfigUITestBase::finishAPMCompassCal(MockLink& link)
{
    TestFixtures::advanceCalibration(link, 9);  // 20% through 100%, then MAG_CAL_REPORT
    QVERIFY2(findVisibleItem(_rootItem, QStringLiteral("postOnboardCompassCalibrationDialog"), TestTimeout::longMs()), "Post-compass-cal dialog not shown");
    Vehicle* const vehicle = MultiVehicleManager::instance()->activeVehicle();
    QVERIFY(vehicle);
    QVERIFY2(vehicle->rebootRequired(), "Compass calibration did not latch rebootRequired");
    QVERIFY2(clickButton(QStringLiteral("popupDialog_acceptButton")), "Failed to dismiss post-compass-cal dialog");
}

QPair<int, int> VehicleConfigUITestBase::countRows(const QString& prefix, const QStringList& excluded) const
{
    int visible = 0;
    int total = 0;
    const std::function<void(QQuickItem*)> count = [&](QQuickItem* item) {
        const QString name = item->objectName();
        if (name.startsWith(prefix) && !excluded.contains(name)) {
            total++;
            if (item->isVisible()) {
                visible++;
            }
        }
        for (QQuickItem* child : item->childItems()) {
            count(child);
        }
    };
    count(_rootItem);
    return {visible, total};
}
