#pragma once

#include "QmlUITestBase.h"

/// Tests that the virtual joystick thumb pads keep their grabs against the Fly View map's pan
/// DragHandler (issue #15651).
class FlyViewVirtualJoystickGrabUITest : public QmlUITestBase
{
    Q_OBJECT

private slots:
    void _testMouseDragOnPadKeepsTheStickAndDoesNotPanTheMap();
    void _testTouchDragOnPadKeepsTheStickAndDoesNotPanTheMap();
};
