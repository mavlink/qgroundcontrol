#pragma once

#include "OfflineMapUITestBase.h"

/// UI tests for the offline maps import and export flows: exporting selected sets to a file,
/// importing them back with the replace option, and the error dialog on a failed import.
class OfflineMapImportExportUITest : public OfflineMapUITestBase
{
    Q_OBJECT

private slots:
    UT_PARAMETERIZED_TEST(_exportedSetRoundTripsThroughImport);
    void _importErrorShowsErrorDialog();
};
