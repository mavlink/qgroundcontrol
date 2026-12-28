#pragma once

#include "UnitTest.h"

/// Tests for QGCFileHelper (generic file system utilities)
class QGCFileHelperTest : public UnitTest
{
    Q_OBJECT

private slots:
    // exists() tests
    void _testExistsRegularFile();
    void _testExistsDirectory();
    void _testExistsNonExistent();
    void _testExistsQtResource();

    // isInDirectory() tests
    UT_PARAMETERIZED_TEST(_testIsInDirectory);

    // fileNameIssue() tests
    UT_PARAMETERIZED_TEST(_testFileNameIssue);

    // ensureDirectoryExists() tests
    void _testEnsureDirectoryExistsAlreadyExists();
    void _testEnsureDirectoryExistsCreate();
    void _testEnsureDirectoryExistsNested();

    // ensureParentExists() tests
    void _testEnsureParentExistsAlreadyExists();
    void _testEnsureParentExistsCreate();
    void _testEnsureParentExistsNested();

    // optimalBufferSize() tests
    void _testOptimalBufferSizeConstants();
    void _testOptimalBufferSizeWithinBounds();
    void _testOptimalBufferSizeCached();
    void _testOptimalBufferSizeWithPath();

    // atomicWrite() tests
    void _testAtomicWriteBasic();
    void _testAtomicWriteOverwrite();
    void _testAtomicWriteCreatesParent();
    void _testAtomicWriteEmptyPath();
    void _testAtomicWriteEmptyData();

    // Disk space utilities tests
    void _testAvailableDiskSpaceBasic();
    void _testAvailableDiskSpaceEmptyPath();
    void _testAvailableDiskSpaceVolumeWithoutSize();
    void _testHasSufficientDiskSpaceBasic();
    void _testHasSufficientDiskSpaceZeroBytes();
    void _testHasSufficientDiskSpaceWithMargin();

    // URL/Path utilities tests
    void _testToLocalPathPlainPaths();
    void _testToLocalPathFileUrls();
    void _testToLocalPathQrcUrls();
    void _testIsLocalPath();
    void _testIsQtResource();

    // Checksum utilities tests
    void _testComputeHash();
    void _testComputeFileHash();
    void _testVerifyFileHash();
    void _testHashAlgorithmName();

    // Temporary file utilities tests
    void _testTempDirectory();
    void _testUniqueTempPath();
    UT_PARAMETERIZED_TEST(_downloadPathKeepsPlainExtension);
    void _testCreateTempFile();
    void _testCreateTempFileWithTemplate();
    void _testCreateTempCopy();
    void _testReplaceFileFromTemp();
    void _testReplaceFileFromTempWithBackup();
    void _testCopyDirectoryRecursively();
    void _testMoveFileOrCopyFile();
    void _testMoveFileOrCopyDirectory();
    void _testReplaceFileFromTempInvalidArgs();
    UT_PARAMETERIZED_TEST(_safeFileNameIsASingleSegment);
};
