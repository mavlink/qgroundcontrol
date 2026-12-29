#pragma once

#include <memory>

#include "VideoManagerTestBase.h"

class QQuickItem;
class QQuickWindow;

namespace TestFixtures {

class QmlFactory;

}  // namespace TestFixtures

/// The video's QML: VideoView with its overlays, the Fly View's video and tiles around it, the video health
/// and statistics, each showing a VideoManager whose sources play into
/// FakeVideoReceivers.
class VideoQmlTest : public VideoManagerTestBase
{
    Q_OBJECT

private slots:
    void _testPlaceholderTellsWhyThereIsNoVideo_data();
    void _testPlaceholderTellsWhyThereIsNoVideo();
    void _testQmlVideoOutputRegistersItself();
    void _testStreamStatsReachQml();
    void _testStatsGroupShowsCamera();
    void _testVideoHealthReportsMeasuredSource();
    void _testSourceStatsShowMeasuredSources();
    void _testVideoViewFitsVideo_data();
    void _testVideoViewFitsVideo();
    void _testTelemetryOverlayFollowsTelemetry();
    void _testCameraPinchAndWheelZoomSteps();
    void _testCompassStripMarksBearings_data();
    void _testCompassStripMarksBearings();
    void _testCameraTracksWhatIsPointedAt_data();
    void _testCameraTracksWhatIsPointedAt();
    void _testTilesShowEveryOtherSource();
    void _testHiddenTilesLetGoOfTheirStreams();
    void _testTappedTileTakesMainView();
    void _testDetachedTilePlaysInWindow();
    void _testDraggedHandleResizesTiles();
    void _testFlyViewLeavesTapsOnTilesToThem();
    void _testTargetIsChosenInCamerasMainVideo_data();
    void _testTargetIsChosenInCamerasMainVideo();
    void _testVideoViewReportsClicksAndDrags();
    void _testVideoViewReportsHolds();

private:
    /// The Fly View's video and tiles in @p window, once that shows; null if it doesn't.
    std::unique_ptr<QQuickItem> _showFlyView(TestFixtures::QmlFactory& engine, QQuickWindow& window);
    /// Attaches a USB camera and chooses it for a tile.
    void _playTileCamera();
};
