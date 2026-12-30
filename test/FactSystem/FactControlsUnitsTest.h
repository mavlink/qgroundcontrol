#pragma once

#include "QmlComponentTest.h"

class FactControlsUnitsTest : public QmlComponentTest
{
    Q_OBJECT

private slots:
    void _factTextFieldFocusOutKeepsRawValue_test();
    void _factSliderTracksUnitsChangeAfterDrag_test();
    void _factSliderRepositionsOnUnitsChange_test();
};
