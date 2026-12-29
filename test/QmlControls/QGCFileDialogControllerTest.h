#pragma once

#include "UnitTest.h"

class QGCFileDialogControllerTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _importFile_test_data();
    void _importFile_test();
    void _importFileFailure_test();
    void _importShapefile_test_data();
    void _importShapefile_test();
    void _importKeepsFileSavedMeanwhile_test();
};
