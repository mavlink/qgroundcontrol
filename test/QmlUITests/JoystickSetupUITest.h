#pragma once

#include <memory>

#include "VehicleConfigUITestBase.h"

class Joystick;
class WheelJoystick;

/// UI tests for the Axes, Mixing and command parts of the Joystick setup page, with a racing wheel and pedals
/// as the active joystick and a PX4 MockLink vehicle connected
class JoystickSetupUITest : public VehicleConfigUITestBase
{
    Q_OBJECT

public:
    JoystickSetupUITest();
    ~JoystickSetupUITest() override;

private slots:
    void cleanup() override;

    void _calibrateReverseAndTrimAxes();
    void _mixPedalsIntoThrottle();
    void _editCommands();
    void _pageFitsWindow();

private:
    /// Connects the wheel as the active joystick and opens its setup page on the tab at @a tabIndex.
    /// Check QTest::currentTestFailed() afterwards.
    Joystick* _openJoystickPage(int tabIndex);
    /// Calibrates the wheel through the Joystick API, for tests about other parts of the page
    void _calibrate();
    /// Moves the wheel and pedals; the joystick polling thread picks the new position up
    void _moveWheel(int steering, int gas, int brake);
    /// Text shown by the item with @a objectName
    QString _text(const QString& objectName) const;
    /// Types @a text into the field with @a objectName and finishes editing
    bool _enterText(const QString& objectName, const QString& text);
    /// Picks the entry at @a index in the combo box with @a objectName
    bool _activate(const QString& objectName, int index);
    bool _click(const QString& objectName);
    /// Emits clicked on the control with @a objectName, toggling it first when it is checkable. For controls at the
    /// end of the commands rows, which the setup page cannot scroll into view.
    bool _trigger(const QString& objectName);

    std::unique_ptr<WheelJoystick> _wheel;
};
