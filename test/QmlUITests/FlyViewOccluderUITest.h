#pragma once

#include "QmlUITestBase.h"

/// UI test for Fly View map following around the widgets covering the map (occluders), and
/// for what the map shows beside them.
class FlyViewOccluderUITest : public QmlUITestBase
{
    Q_OBJECT

private slots:
    void _testVehicleUnderWidgetRecenters();
    void _testHiddenTilesOccludeShowButtonOnly();
    void _testMapCreditIsClearOfTheWidgets();
};
