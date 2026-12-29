#pragma once

#include "UnitTest.h"

class LabelledFactBrowseTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _longPathStaysWithinContainer_test();
    void _chosenFileCanBeCleared_test();
};
