#pragma once

#include <memory>

#include "UnitTest.h"

class FakeVideoReceiver;
class QTemporaryDir;
class VideoRecordingService;
class VideoStreamController;

namespace VideoTestHelpers {

class FactRestorer;

}

class VideoRecordingServiceTest : public UnitTest
{
    Q_OBJECT

public:
    VideoRecordingServiceTest();
    ~VideoRecordingServiceTest() override;

private slots:
    void init() override;
    void cleanup() override;

    void _testUniqueBaseName();
    void _testRecordsActiveStreams();
    void _testCameraRecordsAsTheVideo();
    void _testRecordingFollowsItsSource();
    void _testNothingToRecord();
    void _testSubtitlesFollowEachFile();
    void _testRecordingFailureReachesUser();
    void _testPruneStorage();
    void _testPruneStorageLeavesFilesBeingWritten();
    void _testPruneStorageCountsOnlyRemovedFiles();
    void _testStorageLimitAppliesWhileRecording();
    void _testStartNeedsFreeSpace_data();
    void _testStartNeedsFreeSpace();
    void _testStartShortOfSpaceWaitsForStorageLimit_data();
    void _testStartShortOfSpaceWaitsForStorageLimit();
    void _testRecordingStopsShortOfFreeSpace_data();
    void _testRecordingStopsShortOfFreeSpace();

private:
    void _activate(VideoStreamController* stream);

    std::unique_ptr<VideoTestHelpers::FactRestorer> _facts;
    std::unique_ptr<QTemporaryDir> _saveDir;
    QString _videoDir;
    std::unique_ptr<QObject> _owner;
    VideoStreamController* _primaryStream = nullptr;
    VideoStreamController* _tileStream = nullptr;
    VideoStreamController* _cameraStream = nullptr;
    VideoRecordingService* _service = nullptr;
    FakeVideoReceiver* _primary = nullptr;
    FakeVideoReceiver* _tile = nullptr;
    FakeVideoReceiver* _camera = nullptr;
};
