#pragma once

#include "Joystick.h"

/// Joystick without hardware, axes or buttons, for driving its actions and polling directly
class StubJoystick : public Joystick
{
public:
    explicit StubJoystick(const QString& name)
        : Joystick(name, 0, 0, 0)
    {}

    /// The polling thread calls the functions below
    ~StubJoystick() override { stop(); }

private:
    bool _open() override { return true; }

    void _close() override {}

    bool _update() override { return true; }

    bool _getButton(int /*i*/) const override { return false; }

    int _getAxisValue(int /*axis*/) const override { return 0; }

    bool _getHat(int /*hat*/, int /*i*/) const override { return false; }
};
