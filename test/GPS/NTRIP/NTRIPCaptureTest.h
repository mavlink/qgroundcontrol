#pragma once

#include "UnitTest.h"

/// Checks recorded caster responses against independently decoded messages. See fixtures/SOURCES.md.
class NTRIPCaptureTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _sourceTable_data();
    void _sourceTable();
    void _casterStream_data();
    void _casterStream();
    void _stationPositions();
};
