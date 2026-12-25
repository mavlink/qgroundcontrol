#pragma once

#include <QtCore/QObject>

#include "UnitTest.h"

class ObjectListModelBaseTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _emptyModel();
    void _flatList();
};
