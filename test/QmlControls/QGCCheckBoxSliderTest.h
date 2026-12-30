#pragma once

#include "QmlComponentTest.h"

class QGCCheckBoxSliderTest : public QmlComponentTest
{
    Q_OBJECT

private slots:
    void _unconstrainedLabelStaysOnOneLine_test();
    void _narrowLabelWrapsBesideIndicator_test();
    void _noTextIsIndicatorOnly_test();
    void _explicitTextColorReachesLabel_test();
    void _defaultTextColorFollowsEnabledPalette_test();
};
