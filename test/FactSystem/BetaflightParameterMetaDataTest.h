#pragma once

#include "UnitTest.h"

class BetaflightParameterMetaDataTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _parseParameter();
    void _skipMissingNameOrType();
    void _unknownParameterFallsBack();
    void _loadBundledMetaData();
};
