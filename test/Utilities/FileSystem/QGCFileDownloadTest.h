#pragma once

#include "UnitTest.h"

class QGCFileDownloadTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testFileDownload();
    UT_PARAMETERIZED_TEST(_testFileDownloadRefusedUrl);
    void _testFileDownloadConcurrentStartRejected();
    void _testFileDownloadHashVerificationSuccess();
    void _testFileDownloadCustomOutputPath();
    void _testFileDownloadOutputPathIsDirectory();
    void _testFileDownloadCancelSingleCompletion();
    UT_PARAMETERIZED_TEST(_outputFileNameIsASingleSegment);
    UT_PARAMETERIZED_TEST(_failedDownloadLeavesDestinationUntouched);
    void _httpSchemeIsCaseInsensitive();
    void _testAutoDecompressGzip();
    void _testAutoDecompressDisabled();
    void _testAutoDecompressUncompressedFile();

    // Integration tests (download + compression)
    void _testDownloadAndExtractZip();
    void _testDownloadDecompressAndParse();
};
