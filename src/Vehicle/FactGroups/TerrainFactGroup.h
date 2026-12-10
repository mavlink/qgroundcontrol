#pragma once

#include "FactGroup.h"

class TerrainFactGroup : public FactGroup
{
    Q_OBJECT

    // clang-format off
    Q_PROPERTY(Fact* blocksPending READ blocksPending CONSTANT)
    Q_PROPERTY(Fact* blocksLoaded  READ blocksLoaded  CONSTANT)
    // clang-format on

public:
    explicit TerrainFactGroup(QObject *parent = nullptr);

    Fact *blocksPending() { return &_blocksPendingFact; }
    Fact *blocksLoaded() { return &_blocksLoadedFact; }

private:
    Fact _blocksPendingFact = Fact(0, QStringLiteral("blocksPending"), FactMetaData::valueTypeDouble);
    Fact _blocksLoadedFact = Fact(0, QStringLiteral("blocksLoaded"), FactMetaData::valueTypeDouble);
};
