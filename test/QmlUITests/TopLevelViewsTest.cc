#include "TopLevelViewsTest.h"

#include <algorithm>

#include <QtCore/QRegularExpression>
#include <QtCore/QScopeGuard>
#include <QtQuick/QQuickItem>
#include <QtTest/QTest>

#include "Fact.h"
#include "QtMultimediaVideoReceiver.h"
#include "SettingsFact.h"
#include "SettingsManager.h"
#include "UVCDevices.h"
#include "VideoManager.h"
#include "VideoSettings.h"
#include "VideoStreamController.h"
#include "VideoTestHelpers.h"

UT_REGISTER_TEST(TopLevelViewsTest)

// This test assumes Advanced UI mode is enabled (the default). All views including
// Analyze are expected to be visible.

// Section nav buttons carry a sectionIndex property; match on the label text so
// tests don't depend on section ordering in the page definition JSON.
static QQuickItem* findVisibleSectionButton(QQuickItem* root, const QString& sectionName)
{
    if (!root || !root->isVisible()) {
        return nullptr;
    }
    const auto children = root->childItems();
    if (root->property("sectionIndex").isValid()) {
        for (auto* label : children) {
            if (label->isVisible() && label->property("text").toString() == sectionName) {
                return root;
            }
        }
    }
    for (auto* child : children) {
        if (auto* found = findVisibleSectionButton(child, sectionName)) {
            return found;
        }
    }
    return nullptr;
}

static void setVideoSource(const char* source)
{
    SettingsManager::instance()->videoSettings()->videoSource()->setRawValue(QString::fromLatin1(source));
}

static void collectSettingsDividers(QQuickItem* item, QList<QQuickItem*>& dividers)
{
    if (!item) {
        return;
    }
    if (item->objectName().startsWith(QStringLiteral("settingsDivider_"))) {
        dividers.append(item);
    }
    const auto children = item->childItems();
    for (auto* child : children) {
        collectSettingsDividers(child, dividers);
    }
}

// Settings sidebar dividers are named settingsDivider_<modelIndex>; returns them in model order
static QList<QQuickItem*> findSettingsDividers(QQuickItem* root)
{
    QList<QQuickItem*> dividers;
    collectSettingsDividers(root, dividers);
    std::sort(dividers.begin(), dividers.end(),
              [](const QQuickItem* a, const QQuickItem* b) { return a->objectName().section('_', 1).toInt() < b->objectName().section('_', 1).toInt(); });
    return dividers;
}

static void collectVisibleSettingsButtons(QQuickItem* item, QList<QQuickItem*>& buttons)
{
    if (!item || !item->isVisible()) {
        return;
    }
    if (item->objectName().startsWith(QStringLiteral("settingsButton_"))) {
        buttons.append(item);
    }
    const auto children = item->childItems();
    for (auto* child : children) {
        collectVisibleSettingsButtons(child, buttons);
    }
}

// The sidebar lays page buttons out top to bottom in model order, so the top-most visible
// button is the first available page. Custom builds may insert pages ahead of General.
static QQuickItem* findFirstVisibleSettingsButton(QQuickItem* root)
{
    QList<QQuickItem*> buttons;
    collectVisibleSettingsButtons(root, buttons);
    const auto first =
        std::min_element(buttons.cbegin(), buttons.cend(), [](const QQuickItem* a, const QQuickItem* b) { return a->mapToScene(QPointF()).y() < b->mapToScene(QPointF()).y(); });
    return (first == buttons.cend()) ? nullptr : *first;
}

// The visible control of a settings group that edits fact
static QQuickItem* findVisibleFactControl(QQuickItem* root, const Fact* fact)
{
    if (!root || !root->isVisible()) {
        return nullptr;
    }
    if (root->property("fact").value<Fact*>() == fact) {
        return root;
    }
    const auto children = root->childItems();
    for (auto* child : children) {
        if (auto* found = findVisibleFactControl(child, fact)) {
            return found;
        }
    }
    return nullptr;
}

// A settings page's control by its label, whether it is shown or not
static QQuickItem* findLabelledControl(QQuickItem* root, const QString& label)
{
    if (!root) {
        return nullptr;
    }
    if (root->property("label").toString() == label) {
        return root;
    }
    const auto children = root->childItems();
    for (auto* child : children) {
        if (auto* found = findLabelledControl(child, label)) {
            return found;
        }
    }
    return nullptr;
}

QQuickItem* TopLevelViewsTest::_clickSettingsButton(const QString& pageName)
{
    const QString objectName = QStringLiteral("settingsButton_") + pageName;
    QQuickItem* const button = findVisibleItem(_rootItem, objectName);
    if (!button) {
        QTest::qFail(qPrintable(QStringLiteral("Settings button not found: %1").arg(pageName)), __FILE__, __LINE__);
        return nullptr;
    }
    if (!scrollIntoView(button, QStringLiteral("settings_buttonList"))) {
        QTest::qFail(qPrintable(QStringLiteral("Failed to scroll settings button into view: %1").arg(pageName)), __FILE__, __LINE__);
        return nullptr;
    }
    if (!_clickItemAt(button, 0.5, 0.5, objectName)) {
        return nullptr;
    }
    return button;
}

void TopLevelViewsTest::_testNavigateViews()
{
    QVERIFY_NO_FAILURE(startUI());

    QVERIFY2(findVisibleItem(_rootItem, QStringLiteral("toolbar_qgcLogo")), "Q logo button not found");

    // Navigate to a view and verify which main panels become visible
    auto navigateAndVerify = [this](const QString& view, bool expectFlyView, bool expectPlanView, bool expectToolDrawer) {
        const QString buttonName = QStringLiteral("toolbar_view") + view;
        QVERIFY2(clickToolSelectDropdownButton(buttonName), qPrintable(QStringLiteral("Failed to navigate to %1").arg(view)));

        const int flyTimeout = expectFlyView ? TestTimeout::mediumMs() : 0;
        const int planTimeout = expectPlanView ? TestTimeout::mediumMs() : 0;
        const int drawerTimeout = expectToolDrawer ? TestTimeout::mediumMs() : 0;
        QVERIFY2((findVisibleItem(_rootItem, QStringLiteral("mainView_fly"), flyTimeout) != nullptr) == expectFlyView,
                 qPrintable(QStringLiteral("mainView_fly visibility wrong after switching to %1").arg(view)));
        QVERIFY2((findVisibleItem(_rootItem, QStringLiteral("mainView_plan"), planTimeout) != nullptr) == expectPlanView,
                 qPrintable(QStringLiteral("mainView_plan visibility wrong after switching to %1").arg(view)));
        QVERIFY2((findVisibleItem(_rootItem, QStringLiteral("mainView_toolDrawer"), drawerTimeout) != nullptr) == expectToolDrawer,
                 qPrintable(QStringLiteral("mainView_toolDrawer visibility wrong after switching to %1").arg(view)));
        QTest::qWait(_viewDelay);
    };

    //                      view name      flyView  planView  toolDrawer
    navigateAndVerify(QStringLiteral("Fly"), true, false, false);
    navigateAndVerify(QStringLiteral("Plan"), false, true, false);
    navigateAndVerify(QStringLiteral("Configure"), false, true, true);
    navigateAndVerify(QStringLiteral("Analyze"), false, true, true);
    navigateAndVerify(QStringLiteral("Settings"), false, true, true);

    // Navigate through settings pages that are unconditionally visible
    {
        navigateAndVerify(QStringLiteral("Settings"), false, true, true);

        const QStringList settingsPages = {
            QStringLiteral("General"),    QStringLiteral("Fly View"),    QStringLiteral("Plan View"),      QStringLiteral("ADSB Server"),
            QStringLiteral("Comm Links"), QStringLiteral("App Logging"), QStringLiteral("App Log Viewer"), QStringLiteral("Maps"),
            QStringLiteral("Remote ID"),  QStringLiteral("Telemetry"),   QStringLiteral("Video"),          QStringLiteral("Help"),
        };

        for (const QString& page : settingsPages) {
            if (!_clickSettingsButton(page)) {
                return;
            }

            const QString expectedObjectName = QStringLiteral("settingsPage_") + QString(page).remove(' ');
            QVERIFY2(findVisibleItem(_rootItem, expectedObjectName), qPrintable(QStringLiteral("Settings page objectName not found: %1").arg(expectedObjectName)));
        }
    }

    stopUI();
}

void TopLevelViewsTest::_testSettingsSectionVisibility()
{
    QVERIFY_NO_FAILURE(startUI());

    SettingsManager::instance()->videoSettings()->videoSource()->setRawValue(QString::fromLatin1(VideoSettings::videoSourceRTSP));

    QVERIFY(clickToolSelectDropdownButton(QStringLiteral("toolbar_viewSettings")));

    QQuickItem* const videoButton = _clickSettingsButton(QStringLiteral("Video"));
    if (!videoButton) {
        return;
    }
    QVERIFY(findVisibleItem(_rootItem, QStringLiteral("settingsPage_Video")));

    QQuickItem* settingsSection = nullptr;
    QTRY_VERIFY((settingsSection = findVisibleSectionButton(videoButton->parentItem(), QStringLiteral("Settings"))));
    QVERIFY(scrollIntoView(settingsSection, QStringLiteral("settings_buttonList")));
    QVERIFY(_clickItemAt(settingsSection, 0.5, 0.5, QStringLiteral("section Settings")));

    QVERIFY(findVisibleItem(_rootItem, QStringLiteral("settingsGroup_Settings")));

    setVideoSource(VideoSettings::videoDisabled);

    QTRY_VERIFY(!findVisibleSectionButton(videoButton->parentItem(), QStringLiteral("Settings")));
    QTRY_VERIFY(!findVisibleItem(_rootItem, QStringLiteral("settingsGroup_Settings"), 0));
    QTRY_VERIFY(findVisibleItem(_rootItem, QStringLiteral("settingsGroup_VideoSource"), 0));
    QVERIFY(findVisibleItem(_rootItem, QStringLiteral("settingsPage_Video")));
}

// Primary #14898 regression: hidden sections must not reappear in the nav tree
// after another page is selected and the Video page contents unload.
void TopLevelViewsTest::_testSettingsHiddenSectionAfterPageSwitch()
{
    QVERIFY_NO_FAILURE(startUI());

    SettingsManager::instance()->videoSettings()->videoSource()->setRawValue(QString::fromLatin1(VideoSettings::videoSourceRTSP));

    QVERIFY(clickToolSelectDropdownButton(QStringLiteral("toolbar_viewSettings")));

    QQuickItem* const videoButton = _clickSettingsButton(QStringLiteral("Video"));
    if (!videoButton) {
        return;
    }
    QVERIFY(findVisibleItem(_rootItem, QStringLiteral("settingsPage_Video")));
    QTRY_VERIFY(findVisibleSectionButton(videoButton->parentItem(), QStringLiteral("Settings")));

    setVideoSource(VideoSettings::videoDisabled);
    QTRY_VERIFY(!findVisibleSectionButton(videoButton->parentItem(), QStringLiteral("Settings")));

    // Select another page; the Video entry stays expanded in the nav tree,
    // which is the path that used to resurrect the hidden sections
    if (!_clickSettingsButton(QStringLiteral("General"))) {
        return;
    }
    QTRY_VERIFY(findVisibleItem(_rootItem, QStringLiteral("settingsPage_General"), 0));
    QTRY_VERIFY(!findVisibleSectionButton(videoButton->parentItem(), QStringLiteral("Settings")));
    QTRY_VERIFY(!findVisibleSectionButton(videoButton->parentItem(), QStringLiteral("Connection")));

    // Back to Video: panel must show the remaining content, not go blank
    if (!_clickSettingsButton(QStringLiteral("Video"))) {
        return;
    }
    QTRY_VERIFY(findVisibleItem(_rootItem, QStringLiteral("settingsPage_Video"), 0));
    QTRY_VERIFY(findVisibleItem(_rootItem, QStringLiteral("settingsGroup_VideoSource"), 0));
    QTRY_VERIFY(!findVisibleSectionButton(videoButton->parentItem(), QStringLiteral("Settings")));
}

// When a page collapses to a single visible section while one of its sections is
// selected, the selection must normalize to the page itself so the nav still has
// a checked item.
void TopLevelViewsTest::_testSettingsSectionCollapseToSingle()
{
    // As in a custom build that hides them: their sections would stay without a source.
    VideoSettings* const videoSettings = SettingsManager::instance()->videoSettings();
    const auto setDisplaySettingsVisible = [videoSettings](bool visible) {
        for (Fact* const fact :
             {videoSettings->showAllCameras(), videoSettings->showAllStreams(), videoSettings->videoFit(), videoSettings->gridLines(), videoSettings->showTelemetryOverlay()}) {
            qobject_cast<SettingsFact*>(fact)->setUserVisible(visible);
        }
    };
    setDisplaySettingsVisible(false);
    const auto restoreDisplaySettings = qScopeGuard([setDisplaySettingsVisible] { setDisplaySettingsVisible(true); });

    QVERIFY_NO_FAILURE(startUI());

    SettingsManager::instance()->videoSettings()->videoSource()->setRawValue(QString::fromLatin1(VideoSettings::videoSourceRTSP));

    QVERIFY(clickToolSelectDropdownButton(QStringLiteral("toolbar_viewSettings")));

    QQuickItem* const videoButton = _clickSettingsButton(QStringLiteral("Video"));
    if (!videoButton) {
        return;
    }
    QVERIFY(findVisibleItem(_rootItem, QStringLiteral("settingsPage_Video")));

    // Select the always-visible "Video Source" section
    QQuickItem* sourceSection = nullptr;
    QTRY_VERIFY((sourceSection = findVisibleSectionButton(videoButton->parentItem(), QStringLiteral("Video Source"))));
    QVERIFY(_clickItemAt(sourceSection, 0.5, 0.5, QStringLiteral("section Video Source")));
    QTRY_VERIFY(!videoButton->property("checked").toBool());

    // Disabling the source hides the other sections, leaving only "Video Source"
    setVideoSource(VideoSettings::videoDisabled);

    QTRY_VERIFY(!findVisibleSectionButton(videoButton->parentItem(), QStringLiteral("Video Source")));
    QTRY_VERIFY(videoButton->property("checked").toBool());
    QTRY_VERIFY(findVisibleItem(_rootItem, QStringLiteral("settingsGroup_VideoSource"), 0));
}

// When the selected page becomes entirely unavailable the view must fall back to
// the first available page instead of leaving stale content or a blank panel.
void TopLevelViewsTest::_testSettingsPageUnavailableFallback()
{
    QVERIFY_NO_FAILURE(startUI());

    VideoSettings* const videoSettings = SettingsManager::instance()->videoSettings();
    const auto restoreUserVisible = qScopeGuard([videoSettings] { videoSettings->setUserVisible(true); });

    QVERIFY(clickToolSelectDropdownButton(QStringLiteral("toolbar_viewSettings")));

    if (!_clickSettingsButton(QStringLiteral("Video"))) {
        return;
    }
    QTRY_VERIFY(findVisibleItem(_rootItem, QStringLiteral("settingsPage_Video"), 0));

    videoSettings->setUserVisible(false);

    QTRY_VERIFY(!findVisibleItem(_rootItem, QStringLiteral("settingsButton_Video"), 0));
    QTRY_VERIFY(!findVisibleItem(_rootItem, QStringLiteral("settingsPage_Video"), 0));

    QQuickItem* const firstButton = findFirstVisibleSettingsButton(_rootItem);
    QVERIFY(firstButton);
    QTRY_VERIFY2(firstButton->property("checked").toBool(), qPrintable(firstButton->objectName()));

    QQuickItem* const rightPanel = findVisibleItem(_rootItem, QStringLiteral("settings_rightPanel"));
    QVERIFY(rightPanel);
    QTRY_VERIFY(rightPanel->property("item").value<QQuickItem*>());
}

// Search must not match or offer navigation to sections that are hidden.
void TopLevelViewsTest::_testSettingsSearchExcludesHiddenSections()
{
    QVERIFY_NO_FAILURE(startUI());

    SettingsManager::instance()->videoSettings()->videoSource()->setRawValue(QString::fromLatin1(VideoSettings::videoSourceRTSP));

    QVERIFY(clickToolSelectDropdownButton(QStringLiteral("toolbar_viewSettings")));

    QQuickItem* const searchField = findVisibleItem(_rootItem, QStringLiteral("settings_searchField"));
    QVERIFY(searchField);

    // "zero-copy" is a keyword of the Video page's hideable "Settings" section
    searchField->setProperty("text", QStringLiteral("zero-copy"));
    QQuickItem* videoButton = nullptr;
    QTRY_VERIFY((videoButton = findVisibleItem(_rootItem, QStringLiteral("settingsButton_Video"), 0)));
    QTRY_VERIFY(findVisibleSectionButton(videoButton->parentItem(), QStringLiteral("Settings")));

    setVideoSource(VideoSettings::videoDisabled);

    QTRY_VERIFY(!findVisibleItem(_rootItem, QStringLiteral("settingsButton_Video"), 0));

    // The page vanished because its only search match is in the now-hidden section,
    // not because the page became unavailable: clearing the search brings it back
    searchField->setProperty("text", QString());
    QTRY_VERIFY(findVisibleItem(_rootItem, QStringLiteral("settingsButton_Video"), 0));
}

// A divider only shows between two groups that both contain an available page. The
// trailing divider precedes the debug-only pages, so it must hide in release builds.
void TopLevelViewsTest::_testSettingsDividerVisibility()
{
    QVERIFY_NO_FAILURE(startUI());

    QVERIFY(clickToolSelectDropdownButton(QStringLiteral("toolbar_viewSettings")));
    QVERIFY(findVisibleItem(_rootItem, QStringLiteral("settings_buttonList")));

    // SettingsPages.json: dividers after Plan View, after Video, after Help
    const QList<QQuickItem*> dividers = findSettingsDividers(_rootItem);
    QCOMPARE(dividers.size(), 3);
    QTRY_VERIFY(dividers[0]->isVisible());
    QTRY_VERIFY(dividers[1]->isVisible());
    // All test builds include MockLink, including Release.
    QVERIFY(findVisibleItem(_rootItem, QStringLiteral("settingsButton_Mock Link")));
    QTRY_VERIFY(dividers[2]->isVisible());

    // Search flattens the list into matches only
    QQuickItem* const searchField = findVisibleItem(_rootItem, QStringLiteral("settings_searchField"));
    QVERIFY(searchField);
    searchField->setProperty("text", QStringLiteral("video"));
    for (QQuickItem* divider : dividers) {
        QTRY_VERIFY(!divider->isVisible());
    }

    searchField->setProperty("text", QString());
    QTRY_VERIFY(dividers[0]->isVisible());
    QTRY_VERIFY(dividers[1]->isVisible());
    QTRY_VERIFY(dividers[2]->isVisible());
}

// With no vehicle the component group is empty and Parameters is hidden: the divider
// after Summary shows only because Firmware follows it, and the one before
// Parameters/Firmware must not leave a dangling gap.
void TopLevelViewsTest::_testVehicleConfigDividersNoVehicle()
{
    QVERIFY_NO_FAILURE(startUI());

    QVERIFY(widenWindowForSidebar());
    QVERIFY(clickToolSelectDropdownButton(QStringLiteral("toolbar_viewConfigure")));
    QVERIFY(findVisibleItem(_rootItem, QStringLiteral("vehicleConfig_root")));

    QQuickItem* const parametersButton = findItem(_rootItem, QStringLiteral("vehicleConfig_parametersButton"));
    QQuickItem* const firmwareButton = findItem(_rootItem, QStringLiteral("vehicleConfig_firmwareButton"));
    QQuickItem* const summaryDivider = findItem(_rootItem, QStringLiteral("vehicleConfig_summaryDivider"));
    QQuickItem* const componentsDivider = findItem(_rootItem, QStringLiteral("vehicleConfig_componentsDivider"));
    QVERIFY(parametersButton);
    QVERIFY(firmwareButton);
    QVERIFY(summaryDivider);
    QVERIFY(componentsDivider);

    QTRY_VERIFY(!parametersButton->isVisible());
    QTRY_VERIFY(firmwareButton->isVisible());
    QTRY_VERIFY(summaryDivider->isVisible());
    QTRY_VERIFY(!componentsDivider->isVisible());
}

void TopLevelViewsTest::_testDiscoveredCameraReceiverSettingsVisible()
{
#ifndef QGC_GST_STREAMING
    QSKIP("GStreamer receiver settings are unavailable in this build");
#else
    // The default source: a camera-advertised stream plays without the user picking one, and nothing writes it.
    SettingsManager::instance()->videoSettings()->videoSource()->setRawValue(QString::fromLatin1(VideoSettings::videoDisabled));

    Fact* const lowLatencyMode = SettingsManager::instance()->videoSettings()->lowLatencyMode();
    lowLatencyMode->setRawValue(false);

    QVERIFY_NO_FAILURE(startUI());

    QVERIFY(clickToolSelectDropdownButton(QStringLiteral("toolbar_viewSettings")));
    if (!_clickSettingsButton(QStringLiteral("Video"))) {
        return;
    }

    QQuickItem* const videoPage = findVisibleItem(_rootItem, QStringLiteral("settingsPage_Video"));
    QVERIFY(videoPage);

    // autoStreamConfig and isStreamSource mirror read-only VideoManager properties. Override the
    // page bindings to isolate these UI visibility rules from camera transport.
    QVERIFY(videoPage->setProperty("autoStreamConfig", true));
    QVERIFY(videoPage->setProperty("isStreamSource", true));

    // The camera's stream leaves no source to pick. The USB camera to show in a tile beside it can be.
    QQuickItem* const sourceGroup = findVisibleItem(_rootItem, QStringLiteral("settingsGroup_VideoSource"));
    QVERIFY(sourceGroup);
    VideoSettings* const videoSettings = SettingsManager::instance()->videoSettings();
    const QQuickItem* const sourceControl = findVisibleFactControl(sourceGroup, videoSettings->videoSource());
    QVERIFY(sourceControl);
    QTRY_VERIFY(!sourceControl->isEnabled());
    const QQuickItem* tileCameraControl = nullptr;
    QTRY_VERIFY((tileCameraControl = findVisibleFactControl(sourceGroup, videoSettings->uvcTileCamera())));
    QVERIFY(tileCameraControl->isEnabled());
    QTRY_VERIFY(!findVisibleItem(_rootItem, QStringLiteral("settingsGroup_Connection"), 0));
    // A camera says what its stream is: there is no ratio to force on it, and no rotation to set.
    QTRY_VERIFY(!findVisibleFactControl(videoPage, videoSettings->forcedAspectRatio()));
    QTRY_VERIFY(!findVisibleFactControl(videoPage, videoSettings->videoRotation()));

    QTRY_VERIFY(findVisibleItem(_rootItem, QStringLiteral("settingsCheckBox_disableWhenDisarmed"), 0));
    QTRY_VERIFY(findVisibleItem(_rootItem, QStringLiteral("settingsCheckBox_lowLatencyMode"), 0));
    QTRY_VERIFY(findVisibleItem(_rootItem, QStringLiteral("settingsTextField_rtpJitterLatencyMs"), 0));
    QTRY_VERIFY(findVisibleItem(_rootItem, QStringLiteral("settingsCheckBox_rtspAutoReconnect"), 0));

    // A stream configured here can be stretched and turned.
    setVideoSource(VideoSettings::videoSourceRTSP);
    QVERIFY(videoPage->setProperty("autoStreamConfig", false));
    QTRY_VERIFY(findVisibleFactControl(videoPage, videoSettings->forcedAspectRatio()));
    QTRY_VERIFY(findVisibleFactControl(videoPage, videoSettings->videoRotation()));

    stopUI();
#endif
}

void TopLevelViewsTest::_testRecordingEncodingSettingsVisible()
{
    // A stream source, which shows the recording settings. Without a URL it plays nothing.
    SettingsManager::instance()->videoSettings()->videoSource()->setRawValue(QString::fromLatin1(VideoSettings::videoSourceRTSP));
    VideoStreamController* const stream = VideoManager::instance()->primaryStream();
    const auto restoreReceiver = qScopeGuard([stream] { stream->setReceiver(nullptr); });

    QVERIFY_NO_FAILURE(startUI());

    QVERIFY(clickToolSelectDropdownButton(QStringLiteral("toolbar_viewSettings")));
    if (!_clickSettingsButton(QStringLiteral("Video"))) {
        return;
    }

    QQuickItem* const videoPage = findVisibleItem(_rootItem, QStringLiteral("settingsPage_Video"));
    QVERIFY(videoPage);
    VideoSettings* const videoSettings = SettingsManager::instance()->videoSettings();
    QQuickItem* const codec = findLabelledControl(videoPage, videoSettings->uvcRecordingCodec()->label());
    QQuickItem* const quality = findLabelledControl(videoPage, videoSettings->uvcRecordingQuality()->label());
    QVERIFY(codec);
    QVERIFY(quality);

    // Nothing encodes the stream's recording: GStreamer's receiver saves the stream as it arrives.
    QVERIFY(!stream->encodesRecordings());
    QVERIFY(!codec->isVisible());
    QVERIFY(!quality->isVisible());

    // Qt Multimedia's receiver encodes it, as the video backend setting or a GStreamer that failed to start brings.
    stream->setReceiver(new QtMultimediaVideoReceiver);
    QTRY_VERIFY(codec->isVisible());
    QTRY_VERIFY(quality->isVisible());

    // A USB camera that isn't attached leaves nothing to record.
    setVideoSource("Unplugged USB Camera");
    QTRY_VERIFY(!codec->isVisible());
    QTRY_VERIFY(!quality->isVisible());

    setVideoSource(VideoSettings::videoSourceRTSP);
    QTRY_VERIFY(codec->isVisible());
    stream->setReceiver(nullptr);
    QTRY_VERIFY(!codec->isVisible());
    QTRY_VERIFY(!quality->isVisible());

    stopUI();
}

void TopLevelViewsTest::_testUsbCameraSettingsShowForTileCamera()
{
    // A stream source: a USB camera plays beside it in a tile, not as the main picture.
    SettingsManager::instance()->videoSettings()->videoSource()->setRawValue(QString::fromLatin1(VideoSettings::videoSourceRTSP));
    VideoSettings* const videoSettings = SettingsManager::instance()->videoSettings();
    VideoManager* const videoManager = VideoManager::instance();
    const auto restoreCamera = qScopeGuard([videoManager] { videoManager->_cameraAttached = &UVCDevices::deviceExists; });

    QVERIFY_NO_FAILURE(startUI());

    QVERIFY(clickToolSelectDropdownButton(QStringLiteral("toolbar_viewSettings")));
    if (!_clickSettingsButton(QStringLiteral("Video"))) {
        return;
    }

    QQuickItem* const videoPage = findVisibleItem(_rootItem, QStringLiteral("settingsPage_Video"));
    QVERIFY(videoPage);
    QQuickItem* const rotation = findLabelledControl(videoPage, videoSettings->uvcCameraRotation()->label());
    QVERIFY(rotation);
    QVERIFY(!rotation->isVisible());

    // The camera the test attaches isn't one Qt knows.
    ignoreLogMessage("Video.UVCCameraController", QtWarningMsg, QRegularExpression(QStringLiteral("No camera named")));
    videoManager->_cameraAttached = [](const QString&) { return true; };
    videoSettings->uvcTileCamera()->setRawValue(QStringLiteral("QGC Test Camera"));
    QTRY_VERIFY(rotation->isVisible());
    QVERIFY(!videoManager->isUvc());

    videoSettings->uvcTileCamera()->setRawValue(QString());
    QTRY_VERIFY(!rotation->isVisible());

    stopUI();
}

void TopLevelViewsTest::_testVideoDisplaySettingsShown()
{
    setVideoSource(VideoSettings::videoSourceUDPH264);

    QVERIFY_NO_FAILURE(startUI());

    const QString indicatorName = QStringLiteral("flyViewCameraStrip_video");
    QQuickItem* indicator = nullptr;
    QTRY_VERIFY((indicator = findVisibleItem(_rootItem, indicatorName, 0)));
    QVERIFY(_clickItemAt(indicator, 0.5, 0.5, indicatorName));

    QQuickItem* const displayGroup = findVisibleItem(_rootItem, QStringLiteral("cameraPanel_videoDisplay"));
    QVERIFY(displayGroup);
    VideoSettings* const videoSettings = SettingsManager::instance()->videoSettings();
    for (const Fact* const fact : {videoSettings->videoFit(), videoSettings->gridLines(), videoSettings->showTelemetryOverlay()}) {
        QVERIFY2(findVisibleFactControl(displayGroup, fact), qPrintable(fact->name()));
    }

    // Without a vehicle there is no camera or gimbal to have a tab.
    QVERIFY(!findVisibleItem(_rootItem, QStringLiteral("cameraPanel_cameraTab"), 0));
    QVERIFY(!findVisibleItem(_rootItem, QStringLiteral("cameraPanel_gimbalTab"), 0));

    stopUI();
}

void TopLevelViewsTest::_testVideoDisplaySettingsShownWithoutSource()
{
    setVideoSource(VideoSettings::videoDisabled);

    QVERIFY_NO_FAILURE(startUI());

    // The Fly View has no way to the camera panel then.
    QVERIFY(!findVisibleItem(_rootItem, QStringLiteral("flyViewCameraStrip_video"), 0));

    QVERIFY(clickToolSelectDropdownButton(QStringLiteral("toolbar_viewSettings")));
    QVERIFY(_clickSettingsButton(QStringLiteral("Video")));
    QVERIFY(findVisibleItem(_rootItem, QStringLiteral("settingsGroup_VideoDisplay")));

    stopUI();
}

void TopLevelViewsTest::_testVideoIndicatorShownWithoutStream()
{
    SettingsManager::instance()->videoSettings()->videoSource()->setRawValue(QString::fromLatin1(VideoSettings::videoDisabled));
    VideoManager* const videoManager = VideoManager::instance();
    VideoStreamController* const stream = videoManager->primaryStream();
    Fact* const disableWhenDisarmed = SettingsManager::instance()->videoSettings()->disableWhenDisarmed();
    const auto restoreVideo = qScopeGuard([videoManager, stream] {
        videoManager->startVideo();
        stream->setReceiver(nullptr);
    });
    auto* const receiver = new FakeVideoReceiver;
    stream->setReceiver(receiver);
    // A main window that closed, as an earlier test's, left the video stopped.
    videoManager->startVideo();

    QVERIFY_NO_FAILURE(startUI());

    // No source, no indicator. The GPS indicator, which always shows, tells that the indicators are up.
    const QString indicatorName = QStringLiteral("flyViewCameraStrip_video");
    QVERIFY(findVisibleItem(_rootItem, QStringLiteral("toolbar_gpsIndicator")));
    QVERIFY(!findVisibleItem(_rootItem, indicatorName, 0));

    // A stream that hasn't arrived is awaited, with nothing to measure.
    setVideoSource(VideoSettings::videoSourceUDPH264);
    QQuickItem* indicator = nullptr;
    QTRY_VERIFY((indicator = findVisibleItem(_rootItem, indicatorName, 0)));
    QVERIFY(verifyText(indicatorName, QStringLiteral("Waiting"), QStringLiteral("awaited stream")));
    QTRY_VERIFY(receiver->active());

    // Its figures take the state's place while it plays.
    VideoStreamStats stats;
    stats.valid = true;
    stats.fps = 24.0;
    receiver->setState(VideoReceiver::State::Streaming);
    receiver->setDecoding(true);
    receiver->setStats(stats);
    QVERIFY(verifyText(indicatorName, QStringLiteral("24"), QStringLiteral("playing stream")));

    receiver->setStats({});
    receiver->setState(VideoReceiver::State::Reconnecting);
    receiver->setDecoding(false);
    QVERIFY(verifyText(indicatorName, QStringLiteral("Reconnecting"), QStringLiteral("lost stream")));

    // The camera panel's "Restart Video" has the stream connect at once.
    QVERIFY(_clickItemAt(indicator, 0.5, 0.5, indicatorName));
    const QString restartName = QStringLiteral("videoStreamRestartButton");
    QVERIFY(findVisibleItem(_rootItem, restartName));
    const int restartsBefore = receiver->restarts;
    QVERIFY(clickButton(restartName));
    QCOMPARE(receiver->restarts, restartsBefore + 1);

    // It lifts what stopped the video, and what disabled it for a disarmed vehicle, which leaves no video to have.
    videoManager->stopVideo();
    QVERIFY(verifyText(indicatorName, QStringLiteral("Stopped"), QStringLiteral("stopped video")));
    QVERIFY(clickButton(restartName));
    QVERIFY(verifyText(indicatorName, QStringLiteral("Waiting"), QStringLiteral("restarted video")));
    QTRY_VERIFY(receiver->active());

    disableWhenDisarmed->setRawValue(true);
    videoManager->_onArmedChanged(false);
    QVERIFY(!videoManager->hasVideo());
    QVERIFY(verifyText(indicatorName, QStringLiteral("Disabled while disarmed"), QStringLiteral("disarmed vehicle")));
    QTRY_VERIFY(!receiver->active());
    QVERIFY(clickButton(restartName));
    QVERIFY(verifyText(indicatorName, QStringLiteral("Waiting"), QStringLiteral("video enabled again")));
    QTRY_VERIFY(receiver->active());

    stopUI();
}

void TopLevelViewsTest::_testCameraPanelRestartsStreamBesideMainCamera()
{
    SettingsManager::instance()->videoSettings()->videoSource()->setRawValue(QString::fromLatin1(VideoSettings::videoSourceUDPH264));
    VideoSettings* const videoSettings = SettingsManager::instance()->videoSettings();
    VideoManager* const videoManager = VideoManager::instance();
    VideoStreamController* const stream = videoManager->primaryStream();
    const auto restoreVideo = qScopeGuard(
        [videoSettings, videoManager, stream, tileCamera = videoSettings->uvcTileCamera()->rawValue(), mainPicture = videoSettings->uvcTileCameraAsMainPicture()->rawValue()] {
            videoManager->_cameraAttached = &UVCDevices::deviceExists;
            videoSettings->uvcTileCameraAsMainPicture()->setRawValue(mainPicture);
            videoSettings->uvcTileCamera()->setRawValue(tileCamera);
            stream->setReceiver(nullptr);
        });
    stream->setReceiver(new FakeVideoReceiver);
    // A main window that closed, as an earlier test's, left the video stopped.
    videoManager->startVideo();

    QVERIFY_NO_FAILURE(startUI());

    const QString indicatorName = QStringLiteral("flyViewCameraStrip_video");
    QQuickItem* indicator = nullptr;
    QTRY_VERIFY((indicator = findVisibleItem(_rootItem, indicatorName, 0)));
    QVERIFY(_clickItemAt(indicator, 0.5, 0.5, indicatorName));
    const QString restartName = QStringLiteral("videoStreamRestartButton");
    QVERIFY(findVisibleItem(_rootItem, restartName));

    // The camera the test attaches isn't one Qt knows.
    ignoreLogMessage("Video.UVCCameraController", QtWarningMsg, QRegularExpression(QStringLiteral("No camera named")));
    videoManager->_cameraAttached = [](const QString&) { return true; };
    videoSettings->uvcTileCamera()->setRawValue(QStringLiteral("QGC Test Camera"));
    videoSettings->uvcTileCameraAsMainPicture()->setRawValue(true);
    QTRY_VERIFY(videoManager->isUvc());
    QVERIFY(stream->tile());

    // The stream plays on in a tile: a restart still applies to it.
    QVERIFY(findVisibleItem(_rootItem, restartName, 0));

    stopUI();
}
