#pragma once

#include "UnitTest.h"

/// Checks that the MockJoystick test utility's virtual device exists and takes every input
class MockJoystickTest : public UnitTest
{
    Q_OBJECT

private slots:
    void initTestCase() override;
    void _createTest();
    void _virtualInputsTest();
};
