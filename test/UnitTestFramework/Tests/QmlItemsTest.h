#pragma once

#include "QmlComponentTest.h"

/// Tests the lookups of QmlItems as the QML replaces its items, and the window of QmlComponentFixture
class QmlItemsTest : public QmlComponentTest
{
    Q_OBJECT

private slots:
    void _recreatedPageIsFoundAgain();
    void _verifyFollowsRecreatedItem();
    void _scopeLeavesOutOtherItems();
    void _deletedRootFindsNothing();
    void _windowStandsInForMainWindow();
};
