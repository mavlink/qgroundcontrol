#pragma once

#include "UnitTest.h"

/// The editor of every mission command each firmware supports for each kind of vehicle.
class MissionCommandTreeEditorTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testEditors_data();
    void _testEditors();
};
