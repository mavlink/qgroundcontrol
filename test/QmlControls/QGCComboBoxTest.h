#pragma once

#include "QmlComponentTest.h"

class QGCComboBoxTest : public QmlComponentTest
{
    Q_OBJECT

private slots:
    void _popupFollowsMovedControl_test_data();
    void _popupFollowsMovedControl_test();
};
