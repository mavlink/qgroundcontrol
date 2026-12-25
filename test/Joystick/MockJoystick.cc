#include "MockJoystick.h"

#include "QGCLoggingCategory.h"
#include "SDLJoystick.h"

QGC_LOGGING_CATEGORY(MockJoystickLog, "Test.Joystick.MockJoystick")

namespace {

QList<int> makeAxisList(int count)
{
    QList<int> axes;
    axes.reserve(count);
    for (int i = 0; i < count; ++i) {
        axes.append(i);
    }
    return axes;
}

}  // namespace

MockJoystick* MockJoystick::create(const QString& name, int axisCount, int buttonCount, int hatCount)
{
    const int instanceId = SDLJoystick::createVirtualJoystick(name, axisCount, buttonCount, hatCount);
    if (instanceId < 0) {
        qCWarning(MockJoystickLog) << "MockJoystick: Failed to create virtual joystick" << name;
        return nullptr;
    }

    // Some SDL backends report newly attached virtual devices asynchronously.
    SDLJoystick::pumpEvents();

    auto* mock = new MockJoystick(name, axisCount, buttonCount, hatCount, instanceId);
    if (!mock->_open()) {
        qCWarning(MockJoystickLog) << "MockJoystick: Failed to open virtual joystick" << name;
        delete mock;
        return nullptr;
    }
    return mock;
}

MockJoystick::MockJoystick(const QString& name, int axisCount, int buttonCount, int hatCount, int virtualInstanceId)
    : JoystickSDL(name,
                  QList<int>(),             // MockJoystick bypasses discover() and always models its axes as raw
                  makeAxisList(axisCount),  // joystick axes, even though SDL may report the virtual device as a gamepad
                  buttonCount, hatCount, virtualInstanceId, false /* rawJoystickMode */, nullptr)
    , _virtualInstanceId(virtualInstanceId)
{}

MockJoystick::~MockJoystick()
{
    _close();
    if (_virtualInstanceId >= 0) {
        SDLJoystick::destroyVirtualJoystick(_virtualInstanceId);
    }
}

bool MockJoystick::isValid() const
{
    return (_virtualInstanceId >= 0) && (_sdlJoystick != nullptr);
}
