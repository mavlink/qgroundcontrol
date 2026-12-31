#pragma once

#include "JoystickSDL.h"

/// Emulate a supported OpenTX radio. SDL registers the synthesized
/// gamepad mapping under the CRC-masked GUID (bus + VID:PID) and reports the mapping's name for
/// later devices with the same ids, so every suite in the process must use the same name.
inline constexpr quint16 kVirtualRCRadioVendor = 0x1209;
inline constexpr quint16 kVirtualRCRadioProduct = 0x4F54;
inline const QString kVirtualRCRadioName = QStringLiteral("Virtual RC Radio");

/// A JoystickSDL backed by an SDL virtual joystick, which is detached on destruction
class MockJoystick : public JoystickSDL
{
    Q_OBJECT

public:
    ~MockJoystick() override;

    /// @return nullptr if creation fails
    static MockJoystick* create(const QString& name = QStringLiteral("Mock Joystick"), int axisCount = 6, int buttonCount = 16, int hatCount = 1);

    [[nodiscard]] bool isValid() const;

    QList<int> halfRangeTriggerChannels() const override { return _halfRangeTriggerChannels; }

    /// Marks channels as half-range trigger outputs for misdetection-recovery tests. MockJoystick
    /// models all axes as raw, so JoystickSDL's _gamepadAxes-based detection never applies.
    void setHalfRangeTriggerChannels(const QList<int>& channels) { _halfRangeTriggerChannels = channels; }

    bool setAxis(int axis, int value) { return setVirtualAxis(axis, value); }
    bool pressButton(int button) { return setVirtualButton(button, true); }
    bool releaseButton(int button) { return setVirtualButton(button, false); }
    bool setHat(int hat, HatDirection direction) { return setVirtualHat(hat, static_cast<quint8>(direction)); }
    bool centerHat(int hat) { return setHat(hat, HatCentered); }

private:
    MockJoystick(const QString& name, int axisCount, int buttonCount, int hatCount, int virtualInstanceId);

    int _virtualInstanceId = -1;
    QList<int> _halfRangeTriggerChannels;
};
