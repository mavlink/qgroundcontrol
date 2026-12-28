#pragma once

#include <optional>

#include "Fixtures/ProcessFixtures.h"
#include "UnitTest.h"

class QGCCachedFileDownloadTest : public UnitTest
{
    Q_OBJECT

private slots:
    void init() override;
    void cleanup() override;

    void _testCachedFileDownloadConstruction();
    void _testCachedFileDownloadCacheDirectory();
    void _testCachedFileDownloadMaxCacheSize();
    void _testCachedFileDownloadEmptyUrl();
    void _testCachedFileDownloadNoCacheDir();
    void _testCachedFileDownloadDownload();
    void _testCachedFileDownloadSyntheticCacheHit();
    void _testCachedFileDownloadCachedPath();
    void _testCachedFileDownloadPreferCache();
    void _testCachedFileDownloadNoCache();
    void _testCachedFileDownloadIsCached();
    void _testCachedFileDownloadIsCachedInvalidTimestamp();
    void _testCachedFileDownloadCacheAge();
    void _testCachedFileDownloadClearCache();
    void _testCachedFileDownloadRemoveFromCache();
    void _testCachedFileDownloadCancel();
    void _testCachedFileDownloadConcurrentDownloadRejected();
    void _testCachedFileDownloadRejectedStartNoFinishedSignal();
    void _testCachedFileDownloadReentrantStartFromCompletion();
    void _testCachedFileDownloadSignals();
    void _downloadsHaveTheirOwnFile();

private:
    std::optional<TestFixtures::TempLocationFixture> _tempLocation;  ///< Downloads stay there until removed
};
