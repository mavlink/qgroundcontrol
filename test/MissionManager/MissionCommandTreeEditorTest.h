#pragma once

#include "UnitTest.h"

class QQmlApplicationEngine;

/// The editor of every mission command each firmware supports for each kind of vehicle.
class MissionCommandTreeEditorTest : public UnitTest
{
    Q_OBJECT

private slots:
    void initTestCase() override;
    void cleanupTestCase() override;
    void _testEditors_data();
    void _testEditors();

private:
    QQmlApplicationEngine* _engine = nullptr;
};
