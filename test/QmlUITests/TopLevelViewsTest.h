#pragma once

#include "QmlUITestBase.h"

/// UI smoke test that loads MainWindow and navigates through all top-level views.
///
/// Clicks through each view accessible from the Q-icon menu (Fly, Plan, Analyze,
/// Configure, Settings) and then through every settings page, verifying no QML
/// errors or warnings occur during navigation.
class TopLevelViewsTest : public QmlUITestBase
{
    Q_OBJECT

public:
    TopLevelViewsTest() = default;

private slots:
    void _testNavigateViews();
    void _testSettingsSectionVisibility();
    void _testSettingsHiddenSectionAfterPageSwitch();
    void _testSettingsSectionCollapseToSingle();
    void _testSettingsPageUnavailableFallback();
    void _testSettingsSearchExcludesHiddenSections();
    void _testSettingsDividerVisibility();
    void _testVehicleConfigDividersNoVehicle();
    void _testDiscoveredCameraReceiverSettingsVisible();
    void _testRecordingEncodingSettingsVisible();
    void _testUsbCameraSettingsShowForTileCamera();
    void _testVideoDisplaySettingsShown();
    void _testVideoDisplaySettingsShownWithoutSource();
    void _testVideoIndicatorShownWithoutStream();
    void _testCameraPanelRestartsStreamBesideMainCamera();

private:
    QQuickItem* _clickSettingsButton(const QString& pageName);
};
