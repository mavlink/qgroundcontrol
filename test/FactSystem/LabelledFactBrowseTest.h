#pragma once

#include "QmlComponentTest.h"

class LabelledFactBrowseTest : public QmlComponentTest
{
    Q_OBJECT

private slots:
    void _longPathStaysWithinContainer_test();
    void _chosenFileCanBeCleared_test();
};
