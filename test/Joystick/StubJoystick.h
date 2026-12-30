#pragma once

#include <atomic>

#include <QtCore/QList>

#include "Joystick.h"

/// Joystick without hardware or buttons, and without axes by default, for driving its actions and polling directly
class StubJoystick : public Joystick
{
public:
    explicit StubJoystick(const QString& name, int axisCount = 0)
        : Joystick(name, axisCount, 0, 0)
    {}

    /// The polling thread calls the functions below
    ~StubJoystick() override { stop(); }

    std::atomic<bool> axisValuesReported = true;
    mutable std::atomic<int> axisValuesReportedChecks = 0;
    /// Value of each axis, 0 for the ones left out. Set before polling starts.
    QList<int> axisValues;

private:
    bool _open() override { return true; }

    void _close() override {}

    bool _update() override { return true; }

    bool _getButton(int /*i*/) const override { return false; }

    int _getAxisValue(int axis) const override { return axisValues.value(axis); }

    bool _axisValuesReported() const override
    {
        axisValuesReportedChecks++;
        return axisValuesReported;
    }

    bool _getHat(int /*hat*/, int /*i*/) const override { return false; }
};
