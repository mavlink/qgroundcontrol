#pragma once

#include <array>
#include <atomic>

#include <QtCore/QVariantMap>

#include "Joystick.h"

/// A racing wheel with pedals reported as one device with 8 axes and 132 buttons, as a Moza R3 with its pedals is. It
/// has no hardware behind it: the joystick polling thread reads the axis positions a test set last, and no button is
/// pressed.
class WheelJoystick : public Joystick
{
public:
    static constexpr int kAxisCount = 8;
    static constexpr int kButtonCount = 132;
    static constexpr int kSteeringAxis = 0;
    static constexpr int kGasAxis = 1;
    static constexpr int kBrakeAxis = 2;
    static constexpr int kClutchAxis = 3;
    static constexpr int kHandbrakeAxis = 4;

    /// The pedals rest at the top of their travel and report AxisMin when floored
    static constexpr int kPedalReleased = AxisMax;
    static constexpr int kPedalFloored = AxisMin;
    /// The handbrake lever rests at AxisMin
    static constexpr int kHandbrakeReleased = AxisMin;

    explicit WheelJoystick(const QString& name)
        : Joystick(name, kAxisCount, kButtonCount, 0)
    {
        setPosition(0, kPedalReleased, kPedalReleased);
    }

    void setPosition(int steering, int gas, int brake, int clutch = kPedalReleased, int handbrake = kHandbrakeReleased)
    {
        _axisValues[kSteeringAxis] = steering;
        _axisValues[kGasAxis] = gas;
        _axisValues[kBrakeAxis] = brake;
        _axisValues[kClutchAxis] = clutch;
        _axisValues[kHandbrakeAxis] = handbrake;
    }

    /// One input of an axis mix, as Joystick::setAxisMixInputs takes it
    static QVariantMap mixInput(int axis, double weight, bool inverted = false) { return QVariantMap{{"axis", axis}, {"weight", weight}, {"inverted", inverted}}; }

    bool hasButton(int button) const override { return (button >= 0) && (button < kButtonCount); }

    QString buttonLabelForType(int button) const override { return QStringLiteral("Button %1").arg(button); }

    QVector<int> axisValues() const
    {
        QVector<int> values;
        for (const std::atomic<int>& value : _axisValues) {
            values.append(value);
        }
        return values;
    }

private:
    bool _open() override { return true; }

    void _close() override {}

    bool _update() override { return true; }

    bool _getButton(int /*i*/) const override { return false; }

    int _getAxisValue(int axis) const override { return ((axis >= 0) && (axis < kAxisCount)) ? _axisValues[axis].load() : 0; }

    bool _getHat(int /*hat*/, int /*i*/) const override { return false; }

    std::array<std::atomic<int>, kAxisCount> _axisValues{};
};
