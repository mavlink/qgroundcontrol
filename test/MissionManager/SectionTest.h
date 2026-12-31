#pragma once

#include "VisualMissionItemTest.h"

class Section;
class SimpleMissionItem;

/// Unit test for Sections
class SectionTest : public VisualMissionItemTest
{
    Q_OBJECT

public:
    SectionTest() = default;

    void init() override;
    void cleanup() override;

protected:
    void _createSpy(Section* section, MultiSignalSpy** sectionSpy);
    void _commonScanTest(Section* section);
    void _checkSectionItems(Section& section, const QList<const MissionItem*>& expected = {});

    SimpleMissionItem* _simpleItem = nullptr;
};
