#pragma once

#include "QmlComponentTest.h"

class PreFlightCheckModelTest : public QmlComponentTest
{
    Q_OBJECT

private slots:
    void _groupLocks_data();
    void _groupLocks();
};
