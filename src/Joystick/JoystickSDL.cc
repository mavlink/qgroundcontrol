#include "JoystickSDL.h"

#include <array>

#include <SDL3/SDL.h>

#include <QtCore/QMetaObject>
#include <QtCore/QMutex>
#include <QtCore/QSettings>
#include <QtCore/QThread>

#include "JoystickManager.h"
#include "JoystickSettings.h"
#include "QGCLoggingCategory.h"
#include "SDLJoystick.h"

// This is used for testing manual control extensions which require additional axes but all you have is a gamepad/joystick with limited axes.
// Only available on debug builds.
#ifdef QT_DEBUG
// #define TEST_WITH_VIRTUAL_AXES
#endif

QGC_LOGGING_CATEGORY(JoystickSDLLog, "Joystick.JoystickSDL")

/// SDL masks in the order the hat directions are exposed as buttons
static constexpr std::array<uint8_t, 4> kHatButtonMasks = {SDL_HAT_UP, SDL_HAT_DOWN, SDL_HAT_LEFT, SDL_HAT_RIGHT};

/// Discovery cache - the last discover()'s joysticks. Only the main thread changes it; shutdown() empties it.
/// The mutex guards the map alone, for the copy discover() returns off the main thread. Lock order: the SDL
/// joystick lock, if held, comes first, and nothing that can block or re-enter runs under the mutex (only a
/// copy, swap or assignment of the map).
static QMap<QString, Joystick*> s_discoveryCache;
static QMutex s_discoveryCacheMutex;

/// SDL event watcher - uses Qt::QueuedConnection for thread safety
static bool sdlEventWatcher(void* userdata, SDL_Event* event)
{
    Q_UNUSED(userdata);

    JoystickManager* manager = JoystickManager::instance();
    if (!manager) {
        return true;
    }

    switch (event->type) {
    case SDL_EVENT_JOYSTICK_ADDED:
        qCDebug(JoystickSDLLog) << "SDL event: Joystick added, instance ID:" << event->jdevice.which;
        QMetaObject::invokeMethod(manager, "_checkForAddedOrRemovedJoysticks", Qt::QueuedConnection);
        break;
    case SDL_EVENT_JOYSTICK_REMOVED:
        qCDebug(JoystickSDLLog) << "SDL event: Joystick removed, instance ID:" << event->jdevice.which;
        QMetaObject::invokeMethod(manager, "_checkForAddedOrRemovedJoysticks", Qt::QueuedConnection);
        break;
    // Gamepad events ignored - SDL fires both joystick and gamepad events for gamepads
    case SDL_EVENT_GAMEPAD_ADDED:
        qCDebug(JoystickSDLLog) << "SDL event: Gamepad added (ignored, handled via joystick event), instance ID:" << event->gdevice.which;
        break;
    case SDL_EVENT_GAMEPAD_REMOVED:
        qCDebug(JoystickSDLLog) << "SDL event: Gamepad removed (ignored, handled via joystick event), instance ID:" << event->gdevice.which;
        break;

    case SDL_EVENT_JOYSTICK_BATTERY_UPDATED:
        qCDebug(JoystickSDLLog) << "Battery updated for joystick" << event->jbattery.which << "state:" << event->jbattery.state << "percent:" << event->jbattery.percent;
        QMetaObject::invokeMethod(manager, "_handleBatteryUpdated", Qt::QueuedConnection, Q_ARG(int, static_cast<int>(event->jbattery.which)));
        break;

    case SDL_EVENT_GAMEPAD_REMAPPED:
        qCDebug(JoystickSDLLog) << "Gamepad remapped:" << event->gdevice.which;
        QMetaObject::invokeMethod(manager, "_handleGamepadRemapped", Qt::QueuedConnection, Q_ARG(int, static_cast<int>(event->gdevice.which)));
        break;

    case SDL_EVENT_GAMEPAD_TOUCHPAD_DOWN:
    case SDL_EVENT_GAMEPAD_TOUCHPAD_MOTION:
    case SDL_EVENT_GAMEPAD_TOUCHPAD_UP:
        QMetaObject::invokeMethod(manager, "_handleTouchpadEvent", Qt::QueuedConnection, Q_ARG(int, static_cast<int>(event->gtouchpad.which)),
                                  Q_ARG(int, event->gtouchpad.touchpad), Q_ARG(int, event->gtouchpad.finger), Q_ARG(bool, event->type != SDL_EVENT_GAMEPAD_TOUCHPAD_UP),
                                  Q_ARG(float, event->gtouchpad.x), Q_ARG(float, event->gtouchpad.y), Q_ARG(float, event->gtouchpad.pressure));
        break;

    case SDL_EVENT_GAMEPAD_SENSOR_UPDATE:
        QMetaObject::invokeMethod(manager, "_handleSensorUpdate", Qt::QueuedConnection, Q_ARG(int, static_cast<int>(event->gsensor.which)), Q_ARG(int, event->gsensor.sensor),
                                  Q_ARG(float, event->gsensor.data[0]), Q_ARG(float, event->gsensor.data[1]), Q_ARG(float, event->gsensor.data[2]));
        break;

    case SDL_EVENT_JOYSTICK_UPDATE_COMPLETE:
    case SDL_EVENT_GAMEPAD_UPDATE_COMPLETE:
        QMetaObject::invokeMethod(manager, "_handleUpdateComplete", Qt::QueuedConnection,
                                  Q_ARG(int, static_cast<int>(event->common.type == SDL_EVENT_GAMEPAD_UPDATE_COMPLETE ? event->gdevice.which : event->jdevice.which)));
        break;

    default:
        break;
    }

    return true;
}

JoystickSDL::JoystickSDL(const QString& name, const QList<int>& gamepadAxes, const QList<int>& nonGamepadAxes, int buttonCount, int hatCount, int instanceId, bool rawJoystickMode,
                         QObject* parent)
    : Joystick(name,
               static_cast<int>(gamepadAxes.length() + nonGamepadAxes.length())
#ifdef TEST_WITH_VIRTUAL_AXES
                   + 2  // Add 2 virtual axes for testing
#endif
               ,
               buttonCount, hatCount, parent)
    , _gamepadAxes(gamepadAxes)
    , _nonGamepadAxes(nonGamepadAxes)
    , _instanceId(instanceId)
    , _rawJoystickMode(rawJoystickMode)
{
    qCDebug(JoystickSDLLog) << this;
}

JoystickSDL::~JoystickSDL()
{
    // The polling thread calls virtual methods (_update/_close), so it must never outlive the
    // derived part of this object: deleteLater() can fire while the thread is still running,
    // e.g. when a stale cached joystick is dropped during rediscovery.
    stop();
    qCDebug(JoystickSDLLog) << this;
}

quint64 JoystickSDL::_getProperties() const
{
    if (_sdlGamepad) {
        return SDL_GetGamepadProperties(_sdlGamepad);
    }
    if (_sdlJoystick) {
        return SDL_GetJoystickProperties(_sdlJoystick);
    }
    return 0;
}

bool JoystickSDL::_checkVirtualJoystick(const char* methodName) const
{
    if (!_sdlJoystick) {
        qCWarning(JoystickSDLLog) << methodName << "called with null joystick";
        return false;
    }
    if (!isVirtual()) {
        qCWarning(JoystickSDLLog) << methodName << "called on non-virtual joystick:" << _name;
        return false;
    }
    return true;
}

bool JoystickSDL::_hasGamepadCapability(const char* propertyName) const
{
    if (_sdlGamepad) {
        SDL_PropertiesID props = SDL_GetGamepadProperties(_sdlGamepad);
        return SDL_GetBooleanProperty(props, propertyName, false);
    }
    return false;
}

bool JoystickSDL::init()
{
    if (!SDLJoystick::init()) {
        return false;
    }

    SDL_AddEventWatch(sdlEventWatcher, nullptr);
    return true;
}

void JoystickSDL::shutdown(bool deleteDiscoveryCache)
{
    SDL_RemoveEventWatch(sdlEventWatcher, nullptr);
    SDLJoystick::shutdown();

    QMap<QString, Joystick*> cache;
    {
        const QMutexLocker cacheLocker(&s_discoveryCacheMutex);
        cache.swap(s_discoveryCache);
    }
    if (deleteDiscoveryCache) {
        qDeleteAll(cache);
    }
}

bool JoystickSDL::_isKnownRCTransmitter(quint16 vendorId, quint16 productId)
{
    struct VidPid
    {
        quint16 vendorId;
        quint16 productId;
    };

    // See https://github.com/mavlink/qgroundcontrol/issues/11017
    static constexpr VidPid kKnownRCTransmitters[] = {
        {0x1209, 0x4F54},  // OpenTX/EdgeTX radios (RadioMaster TX12/TX16S/Zorro/Pocket/Boxer, ...)
        {0x0483, 0x5710},  // FrSky Taranis in joystick mode
        {0x2E3C, 0x5750},  // RadioMaster AX12 (reports as "FLYSHARK Composite VCP and Joystick")
    };

    for (const VidPid& entry : kKnownRCTransmitters) {
        if ((entry.vendorId == vendorId) && (entry.productId == productId)) {
            return true;
        }
    }
    return false;
}

bool JoystickSDL::_effectiveRawJoystickMode(const QString& name, int instanceId)
{
    if (!SDL_IsGamepad(instanceId)) {
        return false;
    }

    // An explicit per-device setting always wins over the built-in RC transmitter list, so a
    // user choice (or the mode pinned by a completed calibration) survives later list changes
    QSettings settings;
    settings.beginGroup(JoystickSettings::settingsGroupName(name));
    if (settings.contains(JoystickSettings::rawJoystickName)) {
        return settings.value(JoystickSettings::rawJoystickName).toBool();
    }

    // A calibration from before the built-in list existed (e.g. made with a user-supplied SDL
    // mapping) was made in gamepad mode. Pin it explicitly: the calibrated flag is cleared by
    // unrelated setting changes, and losing it must not silently flip the device to raw mode.
    if (settings.value(JoystickSettings::calibratedName, false).toBool()) {
        settings.setValue(JoystickSettings::rawJoystickName, false);
        return false;
    }

    // Stored button assignments carry the same legacy signal even without a calibration: they
    // were made against the gamepad button layout, which raw mode does not preserve.
    if (settings.childGroups().contains(QString::fromLatin1(JoystickSettings::buttonActionArrayGroup))) {
        settings.setValue(JoystickSettings::rawJoystickName, false);
        return false;
    }

    // Pin the list decision at first sight: from then on the explicit key wins, so state stored
    // later (button assignments, calibration-flag changes) can't be mistaken for legacy gamepad
    // settings made before the list applied.
    if (_isKnownRCTransmitter(SDLJoystick::getVendorForInstanceId(instanceId), SDLJoystick::getProductForInstanceId(instanceId))) {
        settings.setValue(JoystickSettings::rawJoystickName, true);
        return true;
    }
    return false;
}

QMap<QString, Joystick*> JoystickSDL::discover()
{
    if (!QThread::isMainThread()) {
        // An empty map would make the caller delete joysticks that the cache still points to
        qCCritical(JoystickSDLLog) << "Internal Error: called off the main thread, returning the previous discovery";
        const QMutexLocker cacheLocker(&s_discoveryCacheMutex);
        return s_discoveryCache;
    }

    QMap<QString, Joystick*> current;
    // Working copy of the cache: joysticks found again move to current, the rest are deleted at the end
    QMap<QString, Joystick*> previous;
    {
        const QMutexLocker cacheLocker(&s_discoveryCacheMutex);
        previous = s_discoveryCache;
    }

    qCDebug(JoystickSDLLog) << "Discovering joysticks";

    // Required on Android before SDL_GetJoysticks() returns devices
    SDLJoystick::pumpEvents();

    SDLJoystick::JoystickLock lock;

    int count = 0;
    SDL_JoystickID* ids = SDL_GetJoysticks(&count);
    if (!ids) {
        qCWarning(JoystickSDLLog) << "SDL_GetJoysticks failed:" << SDL_GetError();
        return current;
    }

    qCDebug(JoystickSDLLog) << "SDL_GetJoysticks returned" << count << "joysticks";
    for (int n = 0; n < count; ++n) {
        const int instanceId = static_cast<int>(ids[n]);
        const QString joystickName = SDLJoystick::getNameForInstanceId(instanceId);
        qCDebug(JoystickSDLLog) << "  [" << n << "] ID:" << ids[n] << "Name:" << joystickName << "IsGamepad:" << SDL_IsGamepad(ids[n])
                                << "GUID:" << SDLJoystick::getGUIDForInstanceId(instanceId)
                                << "Vendor:" << QStringLiteral("0x%1").arg(SDLJoystick::getVendorForInstanceId(instanceId), 4, 16, QLatin1Char('0'))
                                << "Product:" << QStringLiteral("0x%1").arg(SDLJoystick::getProductForInstanceId(instanceId), 4, 16, QLatin1Char('0'))
                                << "Type:" << SDLJoystick::getTypeForInstanceId(instanceId);
    }
    // A user-supplied mapping is the usual fix when SDL's built-in mapping binds a stick to a trigger
    qCDebug(JoystickSDLLog) << "User gamepad mapping file (create to override built-in mappings):" << SDLJoystick::userMappingsFilePath()
                            << "SDL_GAMECONTROLLERCONFIG set:" << qEnvironmentVariableIsSet("SDL_GAMECONTROLLERCONFIG")
                            << "SDL_GAMECONTROLLERCONFIG_FILE set:" << qEnvironmentVariableIsSet("SDL_GAMECONTROLLERCONFIG_FILE");

    for (int n = 0; n < count; ++n) {
        const SDL_JoystickID jid = ids[n];
        const int instanceId = static_cast<int>(jid);
        QString baseName = SDLJoystick::getNameForInstanceId(jid);
        if (baseName.isEmpty()) {
            baseName = QStringLiteral("Joystick %1").arg(jid);
        }
        QString name = baseName;

        // Check cache by instance ID (reconnection of same device)
        bool foundInCache = false;
        for (auto it = previous.begin(); it != previous.end(); ++it) {
            auto* cachedJs = static_cast<JoystickSDL*>(it.value());
            if (static_cast<SDL_JoystickID>(cachedJs->instanceId()) == jid) {
                const bool sameDevice = cachedJs->name() == baseName;
                if (sameDevice && (cachedJs->rawJoystickMode() == _effectiveRawJoystickMode(it.key(), instanceId))) {
                    name = it.key();
                    current[name] = cachedJs;
                    previous.erase(it);
                    foundInCache = true;
                } else {
                    // SDL instance ids can be recycled: a matching id with a changed name is a new device.
                    // A changed raw-joystick mode also needs a new object since the axis layout differs.
                    if (sameDevice) {
                        // The replacement loads these settings in its constructor, and a rescan can get
                        // here before the manager's deferred handling of the mode change
                        cachedJs->_invalidateModeDependentSettings();
                    }
                    cachedJs->deleteLater();
                    previous.erase(it);
                }
                break;
            }
        }
        if (foundInCache) {
            continue;
        }

        // Check cache by name (for joysticks that were disconnected and reconnected)
        if (previous.contains(name) && !current.contains(name)) {
            auto* js = static_cast<JoystickSDL*>(previous[name]);
            if (js->rawJoystickMode() == _effectiveRawJoystickMode(name, instanceId)) {
                current[name] = js;
                js->setInstanceId(instanceId);
                (void) previous.remove(name);
                continue;
            }
            // Raw-joystick mode changed while disconnected: recreate with the new axis layout
            js->_invalidateModeDependentSettings();
            js->deleteLater();
            (void) previous.remove(name);
        }

        // Handle duplicate names by appending a number
        int duplicateIndex = 2;
        while (current.contains(name) || previous.contains(name)) {
            name = QStringLiteral("%1 #%2").arg(baseName).arg(duplicateIndex++);
        }

        QList<int> gamepadAxes;
        QSet<int> joyAxesMappedToGamepad;
        GamepadButtonLayout buttonLayout;

        const bool rawJoystickMode = _effectiveRawJoystickMode(name, instanceId);
        if (rawJoystickMode) {
            QSettings settings;
            settings.beginGroup(JoystickSettings::settingsGroupName(name));
            qCDebug(JoystickSDLLog) << "Treating" << name << "as raw joystick (gamepad mapping ignored):"
                                    << (settings.contains(JoystickSettings::rawJoystickName) ? "per-device setting" : "known RC transmitter VID:PID");
        }

        if (SDL_IsGamepad(jid) && !rawJoystickMode) {
            auto tmpGamepad = SDL_OpenGamepad(jid);
            if (!tmpGamepad) {
                qCWarning(JoystickSDLLog) << "Failed to open gamepad" << jid << SDL_GetError();
                continue;
            }

            if (char* mapping = SDL_GetGamepadMapping(tmpGamepad)) {
                qCDebug(JoystickSDLLog) << "Gamepad mapping for" << name << ":" << mapping;
                SDL_free(mapping);
            } else {
                qCDebug(JoystickSDLLog) << "No gamepad mapping string available for" << name << SDL_GetError();
            }

            // Determine if this gamepad axis is one we should show to the user
            for (int i = 0; i < SDL_GAMEPAD_AXIS_COUNT; i++) {
                if (SDL_GamepadHasAxis(tmpGamepad, static_cast<SDL_GamepadAxis>(i))) {
                    gamepadAxes.append(i);
                }
            }

            // If a sdlJoystick axis is mapped to a sdlGamepad axis, then the axis is represented
            // by both the sdlJoystick interface and the sdlGamepad interface. If this is the case,
            // We'll only show the sdlGamepad interface version of the axis to the user.
            int bindingCount = 0;
            SDL_GamepadBinding** bindings = SDL_GetGamepadBindings(tmpGamepad, &bindingCount);
            if (bindings) {
                for (int i = 0; i < bindingCount; ++i) {
                    SDL_GamepadBinding* binding = bindings[i];
                    if (binding && binding->input_type == SDL_GAMEPAD_BINDTYPE_AXIS && binding->output_type == SDL_GAMEPAD_BINDTYPE_AXIS) {
                        joyAxesMappedToGamepad.insert(binding->input.axis.axis);

                        const SDL_GamepadAxis outAxis = binding->output.axis.axis;
                        const bool isTrigger = outAxis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || outAxis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER;
                        // Trigger outputs are reported 0..32767, so a stick bound here only shows half its travel
                        qCDebug(JoystickSDLLog) << "  Axis binding raw axis" << binding->input.axis.axis << "[" << binding->input.axis.axis_min << ".."
                                                << binding->input.axis.axis_max << "]"
                                                << "->" << SDL_GetGamepadStringForAxis(outAxis) << "[" << binding->output.axis.axis_min << ".." << binding->output.axis.axis_max
                                                << "]" << (isTrigger ? "(trigger: half-range output)" : "");
                    }
                }
                SDL_free(bindings);
            } else {
                qCWarning(JoystickSDLLog) << "Failed to get bindings for" << name << "error:" << SDL_GetError();
            }

            buttonLayout = _readButtonLayout(tmpGamepad);

            SDL_CloseGamepad(tmpGamepad);
        }

        SDL_Joystick* tmpJoy = SDL_OpenJoystick(jid);
        if (!tmpJoy) {
            qCWarning(JoystickSDLLog) << "Failed to open joystick" << jid << SDL_GetError();
            continue;
        }

        QList<int> nonGamepadAxes;
        const int axisCount = SDL_GetNumJoystickAxes(tmpJoy);
        for (int i = 0; i < axisCount; i++) {
            if (!joyAxesMappedToGamepad.contains(i)) {
                nonGamepadAxes.append(i);
            }
        }

        const int buttonCount = SDL_GetNumJoystickButtons(tmpJoy);
        const int hatCount = SDL_GetNumJoystickHats(tmpJoy);
        SDL_CloseJoystick(tmpJoy);

        QStringList gamepadAxisNames;
        for (int gamepadAxis : gamepadAxes) {
            gamepadAxisNames.append(QString::fromUtf8(SDL_GetGamepadStringForAxis(static_cast<SDL_GamepadAxis>(gamepadAxis))));
        }
        qCDebug(JoystickSDLLog) << "Creating JoystickSDL for" << name << "jid:" << jid << "rawAxisCount:" << axisCount << "gamepadAxes (QGC axis 0..):" << gamepadAxisNames
                                << "nonGamepadAxes (raw, appended after):" << nonGamepadAxes;

        auto* const joystick = new JoystickSDL(name, gamepadAxes, nonGamepadAxes, qMax(0, buttonCount), qMax(0, hatCount), instanceId, rawJoystickMode);
        joystick->_buttonLayout = buttonLayout;
        current[name] = joystick;
    }

    SDL_free(ids);

    qCDebug(JoystickSDLLog) << "Discovered" << current.size() << "joysticks:";
    for (auto it = current.begin(); it != current.end(); ++it) {
        auto* js = static_cast<JoystickSDL*>(it.value());
        qCDebug(JoystickSDLLog) << "  " << it.key() << "instanceId:" << js->instanceId();
    }

    for (auto* joystick : std::as_const(previous)) {
        joystick->deleteLater();
    }

    const QMutexLocker cacheLocker(&s_discoveryCacheMutex);
    s_discoveryCache = current;
    return current;
}

//-----------------------------------------------------------------------------
// Joystick Interface Overrides
//-----------------------------------------------------------------------------

bool JoystickSDL::_open()
{
    if (isGamepad()) {
        _sdlGamepad = SDL_OpenGamepad(_instanceId);
        if (!_sdlGamepad) {
            qCWarning(JoystickSDLLog) << "SDL_OpenGamepad failed:" << SDL_GetError();
            return false;
        }
        _sdlJoystick = SDL_GetGamepadJoystick(_sdlGamepad);
    } else {
        _sdlJoystick = SDL_OpenJoystick(_instanceId);
    }

    if (!_sdlJoystick) {
        qCWarning(JoystickSDLLog) << "SDL_JoystickOpen failed:" << SDL_GetError();
        return false;
    }

    qCDebug(JoystickSDLLog) << "Opened" << SDL_GetJoystickName(_sdlJoystick) << "joystick at" << _sdlJoystick << "via" << (_sdlGamepad ? "gamepad API" : "joystick API");

    // Rest values expose half-range trigger bindings: a centered stick bound to a trigger rests near 16384, not 0
    SDL_UpdateJoysticks();
    QList<int> restValues;
    const int totalAxes = static_cast<int>(_gamepadAxes.length() + _nonGamepadAxes.length());
    for (int axis = 0; axis < totalAxes; axis++) {
        restValues.append(_getAxisValue(axis));
    }
    qCDebug(JoystickSDLLog) << "Initial axis values:" << restValues;

    // A real gamepad trigger rests at 0, so a trigger-bound axis resting mid-range is a full-range
    // stick (e.g. an RC transmitter) bound to a half-range trigger output (#11017)
    bool suspect = false;
    if (_sdlGamepad) {
        static constexpr int kTriggerRestSuspectThreshold = 8000;
        for (int axis = 0; axis < _gamepadAxes.length(); axis++) {
            const auto gamepadAxis = static_cast<SDL_GamepadAxis>(_gamepadAxes[axis]);
            const bool isTrigger = (gamepadAxis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER) || (gamepadAxis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER);
            if (isTrigger && (restValues[axis] > kTriggerRestSuspectThreshold)) {
                qCDebug(JoystickSDLLog) << "Trigger-bound axis" << axis << "rests at" << restValues[axis] << "- possible RC transmitter misdetected as gamepad";
                suspect = true;
            }
        }
    }
    if (_gamepadMappingSuspect.exchange(suspect) != suspect) {
        emit gamepadMappingSuspectChanged();
    }

    return true;
}

void JoystickSDL::_close()
{
    if (!_sdlJoystick) {
        qCWarning(JoystickSDLLog) << "Attempt to close null joystick!";
        return;
    }

    qCDebug(JoystickSDLLog) << "Closing joystick" << _name << "at" << _sdlJoystick;

    if (_sdlHaptic) {
        SDL_CloseHaptic(_sdlHaptic);
        _sdlHaptic = nullptr;
    }

    if (_sdlGamepad) {
        SDL_CloseGamepad(_sdlGamepad);
    } else {
        SDL_CloseJoystick(_sdlJoystick);
    }

    _sdlJoystick = nullptr;
    _sdlGamepad = nullptr;
}

bool JoystickSDL::_update()
{
    if (!_sdlJoystick || !SDL_JoystickConnected(_sdlJoystick)) {
        qCWarning(JoystickSDLLog) << "Joystick disconnected during update:" << _name;
        return false;
    }

    if (_sdlGamepad) {
        SDL_UpdateGamepads();
    } else {
        SDL_UpdateJoysticks();
    }

    return true;
}

//-----------------------------------------------------------------------------
// Input State Accessors
//-----------------------------------------------------------------------------

bool JoystickSDL::_getButton(int idx) const
{
    // First try the standardized gamepad set if idx is inside that set
    if (_sdlGamepad && (idx >= 0) && (idx < SDL_GAMEPAD_BUTTON_COUNT)) {
        return SDL_GetGamepadButton(_sdlGamepad, static_cast<SDL_GamepadButton>(idx));
    }

    // Fall back to raw joystick buttons (covers unmapped/extras)
    if (_sdlJoystick && (idx >= 0) && (idx < SDL_GetNumJoystickButtons(_sdlJoystick))) {
        return SDL_GetJoystickButton(_sdlJoystick, idx);
    }

    return false;
}

int JoystickSDL::_getAxisValue(int idx) const
{
    if (idx < 0) {
        return 0;
    }

#ifdef TEST_WITH_VIRTUAL_AXES
    // Handle virtual axes (last 2 axes)
    const int totalPhysicalAxes = _gamepadAxes.length() + _nonGamepadAxes.length();
    if (idx >= totalPhysicalAxes && idx < totalPhysicalAxes + 2) {
        // Check if button 0 is pressed
        bool button0Down = false;
        if (_sdlGamepad) {
            button0Down = SDL_GetGamepadButton(_sdlGamepad, static_cast<SDL_GamepadButton>(0));
        } else if (_sdlJoystick) {
            button0Down = SDL_GetJoystickButton(_sdlJoystick, 0);
        }

        if (button0Down) {
            // When button 0 is down, return values from axis 0 and 1
            const int virtualAxisIdx = idx - totalPhysicalAxes;
            if (virtualAxisIdx == 0) {
                // First virtual axis maps to axis 0
                if (_sdlGamepad && _gamepadAxes.length() > 0) {
                    return SDL_GetGamepadAxis(_sdlGamepad, static_cast<SDL_GamepadAxis>(_gamepadAxes[0]));
                } else if (_sdlJoystick) {
                    return SDL_GetJoystickAxis(_sdlJoystick, 0);
                }
            } else {
                // Second virtual axis maps to axis 1
                if (_sdlGamepad && _gamepadAxes.length() > 1) {
                    return SDL_GetGamepadAxis(_sdlGamepad, static_cast<SDL_GamepadAxis>(_gamepadAxes[1]));
                } else if (_sdlJoystick) {
                    return SDL_GetJoystickAxis(_sdlJoystick, 1);
                }
            }
        } else {
            // When button 0 is up, return centered values
            return 0;
        }
    }
#endif

    if (_sdlGamepad) {
        if (idx < _gamepadAxes.length()) {
            return SDL_GetGamepadAxis(_sdlGamepad, static_cast<SDL_GamepadAxis>(_gamepadAxes[idx]));
        }
        const int nonGamepadIdx = idx - static_cast<int>(_gamepadAxes.length());
        if (nonGamepadIdx < _nonGamepadAxes.length()) {
            return SDL_GetJoystickAxis(_sdlJoystick, _nonGamepadAxes[nonGamepadIdx]);
        }
        return 0;
    }

    return SDL_GetJoystickAxis(_sdlJoystick, idx);
}

bool JoystickSDL::_axisValuesReported() const
{
#ifdef Q_OS_ANDROID
    // Android only delivers axis values with the first motion event. Until then SDL returns 0 for
    // every axis, which is wrong for axes such as triggers that don't rest at the center.
    const int axisCount = SDL_GetNumJoystickAxes(_sdlJoystick);
    for (int axis = 0; axis < axisCount; axis++) {
        if (!SDL_GetJoystickAxisInitialState(_sdlJoystick, axis, nullptr)) {
            return false;
        }
    }
#endif

    return true;
}

bool JoystickSDL::_getHat(int hat, int idx) const
{
    if (idx < 0 || static_cast<size_t>(idx) >= kHatButtonMasks.size()) {
        return false;
    }

    return ((SDL_GetJoystickHat(_sdlJoystick, hat) & kHatButtonMasks[idx]) != 0);
}

//-----------------------------------------------------------------------------
// Haptic and LED
//-----------------------------------------------------------------------------

bool JoystickSDL::hasRumble() const
{
    const quint64 props = _getProperties();
    return props != 0 && SDL_GetBooleanProperty(props, SDL_PROP_JOYSTICK_CAP_RUMBLE_BOOLEAN, false);
}

bool JoystickSDL::hasRumbleTriggers() const
{
    const quint64 props = _getProperties();
    return props != 0 && SDL_GetBooleanProperty(props, SDL_PROP_JOYSTICK_CAP_TRIGGER_RUMBLE_BOOLEAN, false);
}

bool JoystickSDL::hasLED() const
{
    const quint64 props = _getProperties();
    if (props == 0) {
        return false;
    }
    return SDL_GetBooleanProperty(props, SDL_PROP_JOYSTICK_CAP_RGB_LED_BOOLEAN, false) || SDL_GetBooleanProperty(props, SDL_PROP_JOYSTICK_CAP_MONO_LED_BOOLEAN, false);
}

void JoystickSDL::rumble(quint16 lowFreq, quint16 highFreq, quint32 durationMs)
{
    if (_sdlGamepad) {
        if (!SDL_RumbleGamepad(_sdlGamepad, lowFreq, highFreq, durationMs)) {
            qCDebug(JoystickSDLLog) << "Rumble failed:" << SDL_GetError();
        }
    } else if (_sdlJoystick) {
        if (!SDL_RumbleJoystick(_sdlJoystick, lowFreq, highFreq, durationMs)) {
            qCDebug(JoystickSDLLog) << "Rumble failed:" << SDL_GetError();
        }
    }
}

void JoystickSDL::rumbleTriggers(quint16 left, quint16 right, quint32 durationMs)
{
    if (_sdlGamepad) {
        if (!SDL_RumbleGamepadTriggers(_sdlGamepad, left, right, durationMs)) {
            qCDebug(JoystickSDLLog) << "Trigger rumble failed:" << SDL_GetError();
        }
    }
}

void JoystickSDL::setLED(quint8 red, quint8 green, quint8 blue)
{
    if (_sdlGamepad) {
        if (!SDL_SetGamepadLED(_sdlGamepad, red, green, blue)) {
            qCDebug(JoystickSDLLog) << "Set LED failed:" << SDL_GetError();
        }
    } else if (_sdlJoystick) {
        if (!SDL_SetJoystickLED(_sdlJoystick, red, green, blue)) {
            qCDebug(JoystickSDLLog) << "Set LED failed:" << SDL_GetError();
        }
    }
}

bool JoystickSDL::sendEffect(const QByteArray& data)
{
    if (_sdlGamepad && !data.isEmpty()) {
        if (!SDL_SendGamepadEffect(_sdlGamepad, data.constData(), static_cast<int>(data.size()))) {
            qCDebug(JoystickSDLLog) << "sendEffect failed:" << SDL_GetError();
            return false;
        }
        return true;
    }
    return false;
}

//-----------------------------------------------------------------------------
// Device Identity
//-----------------------------------------------------------------------------

QString JoystickSDL::guid() const
{
    if (_sdlJoystick) {
        SDL_GUID sdlGuid = SDL_GetJoystickGUID(_sdlJoystick);
        char guidStr[33];
        SDL_GUIDToString(sdlGuid, guidStr, sizeof(guidStr));
        return QString::fromLatin1(guidStr);
    }
    return QString();
}

quint16 JoystickSDL::vendorId() const
{
    if (_sdlJoystick) {
        return SDL_GetJoystickVendor(_sdlJoystick);
    }
    return 0;
}

quint16 JoystickSDL::productId() const
{
    if (_sdlJoystick) {
        return SDL_GetJoystickProduct(_sdlJoystick);
    }
    return 0;
}

QString JoystickSDL::serial() const
{
    if (_sdlJoystick) {
        const char* serialStr = SDL_GetJoystickSerial(_sdlJoystick);
        if (serialStr) {
            return QString::fromUtf8(serialStr);
        }
    }
    return QString();
}

QString JoystickSDL::deviceType() const
{
    if (_sdlJoystick) {
        SDL_JoystickType type = SDL_GetJoystickType(_sdlJoystick);
        switch (type) {
        case SDL_JOYSTICK_TYPE_GAMEPAD:
            return QStringLiteral("Gamepad");
        case SDL_JOYSTICK_TYPE_WHEEL:
            return QStringLiteral("Wheel");
        case SDL_JOYSTICK_TYPE_ARCADE_STICK:
            return QStringLiteral("Arcade Stick");
        case SDL_JOYSTICK_TYPE_FLIGHT_STICK:
            return QStringLiteral("Flight Stick");
        case SDL_JOYSTICK_TYPE_DANCE_PAD:
            return QStringLiteral("Dance Pad");
        case SDL_JOYSTICK_TYPE_GUITAR:
            return QStringLiteral("Guitar");
        case SDL_JOYSTICK_TYPE_DRUM_KIT:
            return QStringLiteral("Drum Kit");
        case SDL_JOYSTICK_TYPE_ARCADE_PAD:
            return QStringLiteral("Arcade Pad");
        case SDL_JOYSTICK_TYPE_THROTTLE:
            return QStringLiteral("Throttle");
        default:
            return QStringLiteral("Unknown");
        }
    }
    return QString();
}

QString JoystickSDL::path() const
{
    if (_sdlJoystick) {
        const char* devicePath = SDL_GetJoystickPath(_sdlJoystick);
        if (devicePath) {
            return QString::fromUtf8(devicePath);
        }
    }
    return QString();
}

bool JoystickSDL::isVirtual() const
{
    return SDL_IsJoystickVirtual(_instanceId);
}

quint16 JoystickSDL::firmwareVersion() const
{
    if (_sdlJoystick) {
        return SDL_GetJoystickFirmwareVersion(_sdlJoystick);
    }
    return 0;
}

QString JoystickSDL::connectionType() const
{
    if (_sdlGamepad) {
        return SDLJoystick::connectionStateToString(SDL_GetGamepadConnectionState(_sdlGamepad));
    }
    if (_sdlJoystick) {
        return SDLJoystick::connectionStateToString(SDL_GetJoystickConnectionState(_sdlJoystick));
    }
    return QString();
}

//-----------------------------------------------------------------------------
// Player Info
//-----------------------------------------------------------------------------

int JoystickSDL::playerIndex() const
{
    if (_sdlGamepad) {
        return SDL_GetGamepadPlayerIndex(_sdlGamepad);
    }
    if (_sdlJoystick) {
        return SDL_GetJoystickPlayerIndex(_sdlJoystick);
    }
    return -1;
}

void JoystickSDL::setPlayerIndex(int index)
{
    bool success = false;
    if (_sdlGamepad) {
        success = SDL_SetGamepadPlayerIndex(_sdlGamepad, index);
    } else if (_sdlJoystick) {
        success = SDL_SetJoystickPlayerIndex(_sdlJoystick, index);
    }

    if (success) {
        emit playerIndexChanged();
    } else {
        qCDebug(JoystickSDLLog) << "Failed to set player index:" << SDL_GetError();
    }
}

//-----------------------------------------------------------------------------
// Power & Battery Status
//-----------------------------------------------------------------------------

int JoystickSDL::batteryPercent() const
{
    if (_sdlJoystick) {
        int percent = -1;
        SDL_GetJoystickPowerInfo(_sdlJoystick, &percent);
        return percent;
    }
    return -1;
}

QString JoystickSDL::powerState() const
{
    if (!_sdlJoystick) {
        return QString();
    }

    switch (SDL_GetJoystickPowerInfo(_sdlJoystick, nullptr)) {
    case SDL_POWERSTATE_ERROR:
        return QStringLiteral("Error");
    case SDL_POWERSTATE_UNKNOWN:
        return QStringLiteral("Unknown");
    case SDL_POWERSTATE_ON_BATTERY:
        return QStringLiteral("On Battery");
    case SDL_POWERSTATE_NO_BATTERY:
        return QStringLiteral("No Battery");
    case SDL_POWERSTATE_CHARGING:
        return QStringLiteral("Charging");
    case SDL_POWERSTATE_CHARGED:
        return QStringLiteral("Charged");
    default:
        return QString();
    }
}

//-----------------------------------------------------------------------------
// Gamepad Type Detection
//-----------------------------------------------------------------------------

bool JoystickSDL::isGamepad() const
{
    return !_rawJoystickMode && SDL_IsGamepad(_instanceId);
}

bool JoystickSDL::gamepadMappingAvailable() const
{
    return SDL_IsGamepad(_instanceId);
}

QList<int> JoystickSDL::halfRangeTriggerChannels() const
{
    // Gamepad-mode channels are ordered by _gamepadAxes (raw mode leaves it empty, so raw
    // devices report no half-range channels)
    QList<int> channels;
    for (int channel = 0; channel < _gamepadAxes.length(); channel++) {
        const auto gamepadAxis = static_cast<SDL_GamepadAxis>(_gamepadAxes[channel]);
        if ((gamepadAxis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER) || (gamepadAxis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)) {
            channels.append(channel);
        }
    }
    return channels;
}

QString JoystickSDL::gamepadType() const
{
    if (_sdlGamepad) {
        return SDLJoystick::gamepadTypeDisplayName(SDL_GetGamepadType(_sdlGamepad));
    }
    return QString();
}

//-----------------------------------------------------------------------------
// Control Labels
//-----------------------------------------------------------------------------

QString JoystickSDL::axisLabel(int axis) const
{
    if (axis < 0) {
        return tr("Axis %1").arg(axis);
    }

    // Check gamepad axes first
    if (_sdlGamepad && axis < _gamepadAxes.length()) {
        const char* label = SDL_GetGamepadStringForAxis(static_cast<SDL_GamepadAxis>(_gamepadAxes[axis]));
        if (label) {
            return QString::fromUtf8(label);
        }
    }

    // Check non-gamepad axes
    const int nonGamepadIdx = axis - _gamepadAxes.length();
    if (nonGamepadIdx >= 0 && nonGamepadIdx < _nonGamepadAxes.length()) {
        // Non-gamepad axes don't have standard labels, use raw joystick axis number
        return tr("Axis %1").arg(_nonGamepadAxes[nonGamepadIdx]);
    }

    return tr("Axis %1").arg(axis);
}

//-----------------------------------------------------------------------------
// Mapping Management
//-----------------------------------------------------------------------------

QString JoystickSDL::getMapping() const
{
    if (_sdlGamepad) {
        char* mapping = SDL_GetGamepadMapping(_sdlGamepad);
        if (mapping) {
            QString result = QString::fromUtf8(mapping);
            SDL_free(mapping);
            return result;
        }
    }
    return QString();
}

bool JoystickSDL::addMapping(const QString& mapping)
{
    if (mapping.isEmpty()) {
        return false;
    }

    int result = SDL_AddGamepadMapping(qPrintable(mapping));
    if (result == -1) {
        qCWarning(JoystickSDLLog) << "Failed to add gamepad mapping:" << SDL_GetError();
        return false;
    }

    qCDebug(JoystickSDLLog) << "Added gamepad mapping, result:" << result;
    return true;
}

QVariantMap JoystickSDL::getAxisBinding(int axis) const
{
    QVariantMap result;
    result[QStringLiteral("valid")] = false;

    if (axis < 0) {
        return result;
    }

    // Gamepad axes have bindings
    if (_sdlGamepad && axis < _gamepadAxes.length()) {
        const SDL_GamepadAxis gamepadAxis = static_cast<SDL_GamepadAxis>(_gamepadAxes[axis]);
        return SDLJoystick::findBinding(_sdlGamepad, [gamepadAxis](const SDL_GamepadBinding* binding) {
            return binding->output_type == SDL_GAMEPAD_BINDTYPE_AXIS && binding->output.axis.axis == gamepadAxis;
        });
    }

    // Non-gamepad axes map directly to joystick axes (no binding indirection)
    const int nonGamepadIdx = axis - _gamepadAxes.length();
    if (nonGamepadIdx >= 0 && nonGamepadIdx < _nonGamepadAxes.length()) {
        result[QStringLiteral("valid")] = true;
        result[QStringLiteral("inputType")] = static_cast<int>(SDL_GAMEPAD_BINDTYPE_AXIS);
        result[QStringLiteral("inputAxis")] = _nonGamepadAxes[nonGamepadIdx];
        result[QStringLiteral("inputAxisMin")] = -32768;
        result[QStringLiteral("inputAxisMax")] = 32767;
        result[QStringLiteral("direct")] = true;  // Indicates no gamepad mapping, direct joystick access
        return result;
    }

    return result;
}

QVariantMap JoystickSDL::getButtonBinding(int button) const
{
    if (!_sdlGamepad || button < 0 || button >= SDL_GAMEPAD_BUTTON_COUNT) {
        QVariantMap result;
        result[QStringLiteral("valid")] = false;
        return result;
    }

    const SDL_GamepadButton gamepadButton = static_cast<SDL_GamepadButton>(button);
    return SDLJoystick::findBinding(
        _sdlGamepad, [gamepadButton](const SDL_GamepadBinding* binding) { return binding->output_type == SDL_GAMEPAD_BINDTYPE_BUTTON && binding->output.button == gamepadButton; });
}

//-----------------------------------------------------------------------------
// Sensor Support
//-----------------------------------------------------------------------------

bool JoystickSDL::hasGyroscope() const
{
    if (_sdlGamepad) {
        return SDL_GamepadHasSensor(_sdlGamepad, SDL_SENSOR_GYRO);
    }
    return false;
}

bool JoystickSDL::hasAccelerometer() const
{
    if (_sdlGamepad) {
        return SDL_GamepadHasSensor(_sdlGamepad, SDL_SENSOR_ACCEL);
    }
    return false;
}

bool JoystickSDL::setGyroscopeEnabled(bool enabled)
{
    if (_sdlGamepad && hasGyroscope()) {
        if (!SDL_SetGamepadSensorEnabled(_sdlGamepad, SDL_SENSOR_GYRO, enabled)) {
            qCWarning(JoystickSDLLog) << "Failed to" << (enabled ? "enable" : "disable") << "gyroscope:" << SDL_GetError();
            return false;
        }
        return true;
    }
    return false;
}

bool JoystickSDL::setAccelerometerEnabled(bool enabled)
{
    if (_sdlGamepad && hasAccelerometer()) {
        if (!SDL_SetGamepadSensorEnabled(_sdlGamepad, SDL_SENSOR_ACCEL, enabled)) {
            qCWarning(JoystickSDLLog) << "Failed to" << (enabled ? "enable" : "disable") << "accelerometer:" << SDL_GetError();
            return false;
        }
        return true;
    }
    return false;
}

QVector3D JoystickSDL::gyroscopeData() const
{
    // Use cached data from events if available (more efficient than polling)
    if (_gyroDataCached) {
        return _cachedGyroData;
    }

    if (!_sdlGamepad) {
        return QVector3D();
    }
    std::array<float, 3> data = {0.0f, 0.0f, 0.0f};
    if (!SDL_GetGamepadSensorData(_sdlGamepad, SDL_SENSOR_GYRO, data.data(), 3)) {
        // Only log if sensor is supposed to be enabled - otherwise this is expected
        if (SDL_GamepadSensorEnabled(_sdlGamepad, SDL_SENSOR_GYRO)) {
            qCDebug(JoystickSDLLog) << "Failed to get gyroscope data:" << SDL_GetError();
        }
        return QVector3D();
    }
    return QVector3D(data[0], data[1], data[2]);
}

QVector3D JoystickSDL::accelerometerData() const
{
    // Use cached data from events if available (more efficient than polling)
    if (_accelDataCached) {
        return _cachedAccelData;
    }

    if (!_sdlGamepad) {
        return QVector3D();
    }
    std::array<float, 3> data = {0.0f, 0.0f, 0.0f};
    if (!SDL_GetGamepadSensorData(_sdlGamepad, SDL_SENSOR_ACCEL, data.data(), 3)) {
        // Only log if sensor is supposed to be enabled - otherwise this is expected
        if (SDL_GamepadSensorEnabled(_sdlGamepad, SDL_SENSOR_ACCEL)) {
            qCDebug(JoystickSDLLog) << "Failed to get accelerometer data:" << SDL_GetError();
        }
        return QVector3D();
    }
    return QVector3D(data[0], data[1], data[2]);
}

float JoystickSDL::gyroscopeDataRate() const
{
    if (_sdlGamepad) {
        return SDL_GetGamepadSensorDataRate(_sdlGamepad, SDL_SENSOR_GYRO);
    }
    return 0.0f;
}

float JoystickSDL::accelerometerDataRate() const
{
    if (_sdlGamepad) {
        return SDL_GetGamepadSensorDataRate(_sdlGamepad, SDL_SENSOR_ACCEL);
    }
    return 0.0f;
}

//-----------------------------------------------------------------------------
// Touchpad Support
//-----------------------------------------------------------------------------

int JoystickSDL::touchpadCount() const
{
    if (_sdlGamepad) {
        return SDL_GetNumGamepadTouchpads(_sdlGamepad);
    }
    return 0;
}

int JoystickSDL::touchpadFingerCount(int touchpad) const
{
    if (_sdlGamepad) {
        return SDL_GetNumGamepadTouchpadFingers(_sdlGamepad, touchpad);
    }
    return 0;
}

QVariantMap JoystickSDL::getTouchpadFinger(int touchpad, int finger) const
{
    QVariantMap result;
    if (_sdlGamepad) {
        bool down = false;
        float x = 0.0f, y = 0.0f, pressure = 0.0f;
        if (SDL_GetGamepadTouchpadFinger(_sdlGamepad, touchpad, finger, &down, &x, &y, &pressure)) {
            result[QStringLiteral("valid")] = true;
            result[QStringLiteral("down")] = down;
            result[QStringLiteral("x")] = x;
            result[QStringLiteral("y")] = y;
            result[QStringLiteral("pressure")] = pressure;
            return result;
        }
    }
    result[QStringLiteral("valid")] = false;
    return result;
}

//-----------------------------------------------------------------------------
// Trackball Support
//-----------------------------------------------------------------------------

int JoystickSDL::ballCount() const
{
    if (_sdlJoystick) {
        return SDL_GetNumJoystickBalls(_sdlJoystick);
    }
    return 0;
}

QVariantMap JoystickSDL::getBall(int ball) const
{
    QVariantMap result;
    if (_sdlJoystick) {
        int dx = 0, dy = 0;
        if (SDL_GetJoystickBall(_sdlJoystick, ball, &dx, &dy)) {
            result[QStringLiteral("valid")] = true;
            result[QStringLiteral("dx")] = dx;
            result[QStringLiteral("dy")] = dy;
            return result;
        }
    }
    result[QStringLiteral("valid")] = false;
    return result;
}

//-----------------------------------------------------------------------------
// Capability Queries
//-----------------------------------------------------------------------------

bool JoystickSDL::hasButton(int button) const
{
    if ((button < 0) || (button >= buttonCount())) {
        return false;
    }
    if (button >= _buttonCount) {
        const int boundButton = _buttonLayout.hatButtonBindings.value(button - _buttonCount, SDL_GAMEPAD_BUTTON_INVALID);
        // Gamepad buttons past the raw button count are never polled, so there the hat is the only source
        return (boundButton == SDL_GAMEPAD_BUTTON_INVALID) || (boundButton >= _buttonCount);
    }
    if (!_buttonLayout.buttons.isEmpty() && (button < SDL_GAMEPAD_BUTTON_COUNT)) {
        return _buttonLayout.buttons.contains(button);
    }
    return true;
}

bool JoystickSDL::hasAxis(int axis) const
{
    if (_sdlGamepad && axis >= 0 && axis < _gamepadAxes.length()) {
        return SDL_GamepadHasAxis(_sdlGamepad, static_cast<SDL_GamepadAxis>(_gamepadAxes[axis]));
    }
    if (_sdlJoystick) {
        const int totalAxes = _gamepadAxes.length() + _nonGamepadAxes.length()
#ifdef TEST_WITH_VIRTUAL_AXES
            + 2  // Add 2 virtual axes for testing
#endif
            ;
        return axis >= 0 && axis < totalAxes;
    }
    return false;
}

QString JoystickSDL::realGamepadType() const
{
    if (_sdlGamepad) {
        return SDLJoystick::gamepadTypeDisplayName(SDL_GetRealGamepadType(_sdlGamepad));
    }
    return QString();
}

//-----------------------------------------------------------------------------
// Type-Specific Labels
//-----------------------------------------------------------------------------

JoystickSDL::GamepadButtonLayout JoystickSDL::_readButtonLayout(SDL_Gamepad* gamepad)
{
    GamepadButtonLayout layout;
    layout.type = SDL_GetGamepadType(gamepad);
    for (int button = 0; button < SDL_GAMEPAD_BUTTON_COUNT; button++) {
        if (SDL_GamepadHasButton(gamepad, static_cast<SDL_GamepadButton>(button))) {
            layout.buttons.insert(button);
        }
    }

    int bindingCount = 0;
    SDL_GamepadBinding** const bindings = SDL_GetGamepadBindings(gamepad, &bindingCount);
    if (!bindings) {
        return layout;
    }
    for (int i = 0; i < bindingCount; i++) {
        const SDL_GamepadBinding* const binding = bindings[i];
        if (!binding || (binding->input_type != SDL_GAMEPAD_BINDTYPE_HAT) || (binding->output_type != SDL_GAMEPAD_BINDTYPE_BUTTON)) {
            continue;
        }
        for (size_t direction = 0; direction < kHatButtonMasks.size(); direction++) {
            if (binding->input.hat.hat_mask == kHatButtonMasks[direction]) {
                const int hatButton = (binding->input.hat.hat * static_cast<int>(kHatButtonMasks.size())) + static_cast<int>(direction);
                layout.hatButtonBindings.insert(hatButton, binding->output.button);
            }
        }
    }
    SDL_free(bindings);

    return layout;
}

QString JoystickSDL::_gamepadButtonLabel(int type, int button)
{
    const auto gamepadType = static_cast<SDL_GamepadType>(type);
    const auto gamepadButton = static_cast<SDL_GamepadButton>(button);

    switch (SDL_GetGamepadButtonLabelForType(gamepadType, gamepadButton)) {
    case SDL_GAMEPAD_BUTTON_LABEL_A:
        return QStringLiteral("A");
    case SDL_GAMEPAD_BUTTON_LABEL_B:
        return QStringLiteral("B");
    case SDL_GAMEPAD_BUTTON_LABEL_X:
        return QStringLiteral("X");
    case SDL_GAMEPAD_BUTTON_LABEL_Y:
        return QStringLiteral("Y");
    case SDL_GAMEPAD_BUTTON_LABEL_CROSS:
        return tr("Cross");
    case SDL_GAMEPAD_BUTTON_LABEL_CIRCLE:
        return tr("Circle");
    case SDL_GAMEPAD_BUTTON_LABEL_SQUARE:
        return tr("Square");
    case SDL_GAMEPAD_BUTTON_LABEL_TRIANGLE:
        return tr("Triangle");
    default:
        break;
    }

    // SDL only names the face buttons
    const bool isPS3 = gamepadType == SDL_GAMEPAD_TYPE_PS3;
    const bool isPS5 = gamepadType == SDL_GAMEPAD_TYPE_PS5;
    const bool isPlayStation = isPS3 || isPS5 || (gamepadType == SDL_GAMEPAD_TYPE_PS4);
    const bool isXboxOne = gamepadType == SDL_GAMEPAD_TYPE_XBOXONE;
    const bool isXbox = isXboxOne || (gamepadType == SDL_GAMEPAD_TYPE_XBOX360);

    switch (gamepadButton) {
    case SDL_GAMEPAD_BUTTON_BACK:
        if (isPlayStation) {
            return isPS3 ? QStringLiteral("Select") : (isPS5 ? QStringLiteral("Create") : QStringLiteral("Share"));
        }
        return isXboxOne ? QStringLiteral("View") : tr("Back");
    case SDL_GAMEPAD_BUTTON_GUIDE:
        return isPlayStation ? QStringLiteral("PS") : (isXbox ? QStringLiteral("Xbox") : tr("Guide"));
    case SDL_GAMEPAD_BUTTON_START:
        if (isPlayStation && !isPS3) {
            return QStringLiteral("Options");
        }
        return isXboxOne ? QStringLiteral("Menu") : tr("Start");
    case SDL_GAMEPAD_BUTTON_LEFT_STICK:
        return isPlayStation ? QStringLiteral("L3") : (isXbox ? QStringLiteral("LS") : tr("Left Stick"));
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK:
        return isPlayStation ? QStringLiteral("R3") : (isXbox ? QStringLiteral("RS") : tr("Right Stick"));
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
        return isPlayStation ? QStringLiteral("L1") : (isXbox ? QStringLiteral("LB") : tr("Left Shoulder"));
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:
        return isPlayStation ? QStringLiteral("R1") : (isXbox ? QStringLiteral("RB") : tr("Right Shoulder"));
    case SDL_GAMEPAD_BUTTON_DPAD_UP:
        return tr("D-pad Up");
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
        return tr("D-pad Down");
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
        return tr("D-pad Left");
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
        return tr("D-pad Right");
    case SDL_GAMEPAD_BUTTON_MISC1:
        return isPS5 ? tr("Mic") : (isXboxOne ? QStringLiteral("Share") : tr("Misc %1").arg(1));
    case SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1:
        return tr("Right Paddle %1").arg(1);
    case SDL_GAMEPAD_BUTTON_LEFT_PADDLE1:
        return tr("Left Paddle %1").arg(1);
    case SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2:
        return tr("Right Paddle %1").arg(2);
    case SDL_GAMEPAD_BUTTON_LEFT_PADDLE2:
        return tr("Left Paddle %1").arg(2);
    case SDL_GAMEPAD_BUTTON_TOUCHPAD:
        return tr("Touchpad");
    case SDL_GAMEPAD_BUTTON_MISC2:
    case SDL_GAMEPAD_BUTTON_MISC3:
    case SDL_GAMEPAD_BUTTON_MISC4:
    case SDL_GAMEPAD_BUTTON_MISC5:
    case SDL_GAMEPAD_BUTTON_MISC6:
        return tr("Misc %1").arg(button - SDL_GAMEPAD_BUTTON_MISC2 + 2);
    default:
        return tr("Button %1").arg(button);
    }
}

QString JoystickSDL::buttonLabelForType(int button) const
{
    if ((button >= _buttonCount) && (button < buttonCount())) {
        const int hatButton = button - _buttonCount;
        const auto binding = _buttonLayout.hatButtonBindings.constFind(hatButton);
        if (binding != _buttonLayout.hatButtonBindings.constEnd()) {
            const QString label = _gamepadButtonLabel(_buttonLayout.type, *binding);
            return hasButton(button) ? label : tr("%1 (hat)").arg(label);
        }

        const std::array<QString, kHatButtonMasks.size()> directions = {tr("Up"), tr("Down"), tr("Left"), tr("Right")};
        const int directionCount = static_cast<int>(directions.size());
        return tr("Hat %1 %2").arg(hatButton / directionCount + 1).arg(directions[hatButton % directionCount]);
    }
    if (_buttonLayout.buttons.contains(button)) {
        return _gamepadButtonLabel(_buttonLayout.type, button);
    }
    return tr("Button %1").arg(button);
}

//-----------------------------------------------------------------------------
// Haptic/Force Feedback Support
//-----------------------------------------------------------------------------

bool JoystickSDL::hasHaptic() const
{
    if (_sdlJoystick) {
        return SDL_IsJoystickHaptic(_sdlJoystick);
    }
    return false;
}

int JoystickSDL::hapticEffectsCount() const
{
    if (_sdlHaptic) {
        return SDL_GetMaxHapticEffects(_sdlHaptic);
    }
    return 0;
}

bool JoystickSDL::hapticRumbleSupported() const
{
    if (_sdlHaptic) {
        const Uint32 features = SDL_GetHapticFeatures(_sdlHaptic);
        return (features & SDL_HAPTIC_LEFTRIGHT) || (features & SDL_HAPTIC_SINE);
    }
    return false;
}

bool JoystickSDL::hapticRumbleInit()
{
    if (_sdlHaptic) {
        return true;
    }

    if (!_sdlJoystick || !SDL_IsJoystickHaptic(_sdlJoystick)) {
        return false;
    }

    _sdlHaptic = SDL_OpenHapticFromJoystick(_sdlJoystick);
    if (!_sdlHaptic) {
        qCWarning(JoystickSDLLog) << "Failed to open haptic device:" << SDL_GetError();
        return false;
    }

    if (!SDL_InitHapticRumble(_sdlHaptic)) {
        qCWarning(JoystickSDLLog) << "Failed to init haptic rumble:" << SDL_GetError();
        SDL_CloseHaptic(_sdlHaptic);
        _sdlHaptic = nullptr;
        return false;
    }

    qCDebug(JoystickSDLLog) << "Haptic rumble initialized";
    return true;
}

bool JoystickSDL::hapticRumblePlay(float strength, quint32 durationMs)
{
    if (!_sdlHaptic) {
        if (!hapticRumbleInit()) {
            return false;
        }
    }

    if (!SDL_PlayHapticRumble(_sdlHaptic, strength, durationMs)) {
        qCWarning(JoystickSDLLog) << "Failed to play haptic rumble:" << SDL_GetError();
        return false;
    }
    return true;
}

void JoystickSDL::hapticRumbleStop()
{
    if (_sdlHaptic) {
        SDL_StopHapticRumble(_sdlHaptic);
    }
}

//-----------------------------------------------------------------------------
// Mapping Utilities
//-----------------------------------------------------------------------------

QString JoystickSDL::getMappingForGUID(const QString& guid) const
{
    if (guid.isEmpty()) {
        return QString();
    }

    SDL_GUID sdlGuid = SDL_StringToGUID(qPrintable(guid));
    char* mapping = SDL_GetGamepadMappingForGUID(sdlGuid);
    if (mapping) {
        QString result = QString::fromUtf8(mapping);
        SDL_free(mapping);
        return result;
    }
    return QString();
}

//-----------------------------------------------------------------------------
// Virtual Joystick Support
//-----------------------------------------------------------------------------

bool JoystickSDL::setVirtualAxis(int axis, int value)
{
    if (!_checkVirtualJoystick("setVirtualAxis")) {
        return false;
    }

    if (!SDL_SetJoystickVirtualAxis(_sdlJoystick, axis, static_cast<Sint16>(value))) {
        qCDebug(JoystickSDLLog) << "Failed to set virtual axis" << axis << ":" << SDL_GetError();
        return false;
    }
    return true;
}

bool JoystickSDL::setVirtualButton(int button, bool down)
{
    if (!_checkVirtualJoystick("setVirtualButton")) {
        return false;
    }

    if (!SDL_SetJoystickVirtualButton(_sdlJoystick, button, down)) {
        qCDebug(JoystickSDLLog) << "Failed to set virtual button" << button << ":" << SDL_GetError();
        return false;
    }
    return true;
}

bool JoystickSDL::setVirtualHat(int hat, quint8 value)
{
    if (!_checkVirtualJoystick("setVirtualHat")) {
        return false;
    }

    if (!SDL_SetJoystickVirtualHat(_sdlJoystick, hat, value)) {
        qCDebug(JoystickSDLLog) << "Failed to set virtual hat" << hat << ":" << SDL_GetError();
        return false;
    }
    return true;
}

//-----------------------------------------------------------------------------
// Properties/Capability Detection
//-----------------------------------------------------------------------------

bool JoystickSDL::hasMonoLED() const
{
    return _hasGamepadCapability(SDL_PROP_GAMEPAD_CAP_MONO_LED_BOOLEAN);
}

bool JoystickSDL::hasRGBLED() const
{
    return _hasGamepadCapability(SDL_PROP_GAMEPAD_CAP_RGB_LED_BOOLEAN);
}

bool JoystickSDL::hasPlayerLED() const
{
    return _hasGamepadCapability(SDL_PROP_GAMEPAD_CAP_PLAYER_LED_BOOLEAN);
}

//-----------------------------------------------------------------------------
// Connection State
//-----------------------------------------------------------------------------

QString JoystickSDL::connectionState() const
{
    return connectionType();
}

//-----------------------------------------------------------------------------
// Initial Axis State (for drift detection)
//-----------------------------------------------------------------------------

QVariantMap JoystickSDL::getAxisInitialState(int axis) const
{
    QVariantMap result;
    result[QStringLiteral("valid")] = false;
    result[QStringLiteral("value")] = 0;

    if (!_sdlJoystick || axis < 0) {
        return result;
    }

    Sint16 initialValue = 0;
    if (SDL_GetJoystickAxisInitialState(_sdlJoystick, axis, &initialValue)) {
        result[QStringLiteral("valid")] = true;
        result[QStringLiteral("value")] = static_cast<int>(initialValue);
    }
    return result;
}

//-----------------------------------------------------------------------------
// Per-Device Custom Mapping
//-----------------------------------------------------------------------------

bool JoystickSDL::setMapping(const QString& mapping)
{
    if (!_sdlGamepad || mapping.isEmpty()) {
        return false;
    }

    if (!SDL_SetGamepadMapping(SDL_GetJoystickID(_sdlJoystick), qPrintable(mapping))) {
        qCDebug(JoystickSDLLog) << "Failed to set gamepad mapping:" << SDL_GetError();
        return false;
    }
    return true;
}

//-----------------------------------------------------------------------------
// Virtual Joystick Enhancements
//-----------------------------------------------------------------------------

bool JoystickSDL::setVirtualBall(int ball, int dx, int dy)
{
    if (!_checkVirtualJoystick("setVirtualBall")) {
        return false;
    }

    if (!SDL_SetJoystickVirtualBall(_sdlJoystick, ball, static_cast<Sint16>(dx), static_cast<Sint16>(dy))) {
        qCDebug(JoystickSDLLog) << "Failed to set virtual ball" << ball << ":" << SDL_GetError();
        return false;
    }
    return true;
}

bool JoystickSDL::setVirtualTouchpad(int touchpad, int finger, bool down, float x, float y, float pressure)
{
    if (!_checkVirtualJoystick("setVirtualTouchpad")) {
        return false;
    }

    // Validate and clamp touchpad coordinates to valid range [0.0, 1.0]
    const float clampedX = qBound(0.0f, x, 1.0f);
    const float clampedY = qBound(0.0f, y, 1.0f);
    const float clampedPressure = qBound(0.0f, pressure, 1.0f);

    if (x != clampedX || y != clampedY || pressure != clampedPressure) {
        qCDebug(JoystickSDLLog) << "Virtual touchpad coordinates clamped: x" << x << "->" << clampedX << "y" << y << "->" << clampedY << "pressure" << pressure << "->"
                                << clampedPressure;
    }

    if (!SDL_SetJoystickVirtualTouchpad(_sdlJoystick, touchpad, finger, down, clampedX, clampedY, clampedPressure)) {
        qCDebug(JoystickSDLLog) << "Failed to set virtual touchpad" << touchpad << "finger" << finger << ":" << SDL_GetError();
        return false;
    }
    return true;
}

bool JoystickSDL::sendVirtualSensorData(int sensorType, float x, float y, float z)
{
    if (!_checkVirtualJoystick("sendVirtualSensorData")) {
        return false;
    }

    const float data[3] = {x, y, z};
    if (!SDL_SendJoystickVirtualSensorData(_sdlJoystick, static_cast<SDL_SensorType>(sensorType), SDL_GetTicksNS(), data, 3)) {
        qCDebug(JoystickSDLLog) << "Failed to send virtual sensor data:" << SDL_GetError();
        return false;
    }
    return true;
}

//-----------------------------------------------------------------------------
// Cached Sensor Data (Event-Driven Updates)
//-----------------------------------------------------------------------------

void JoystickSDL::updateCachedGyroData(const QVector3D& data)
{
    _cachedGyroData = data;
    _gyroDataCached = true;
    emit gyroscopeDataUpdated(data);
}

void JoystickSDL::updateCachedAccelData(const QVector3D& data)
{
    _cachedAccelData = data;
    _accelDataCached = true;
    emit accelerometerDataUpdated(data);
}

void JoystickSDL::checkConnectionStateChanged()
{
    const QString currentState = connectionState();
    if (currentState != _lastConnectionState && !currentState.isEmpty()) {
        qCDebug(JoystickSDLLog) << "Connection state changed:" << _lastConnectionState << "->" << currentState;
        _lastConnectionState = currentState;
        emit connectionStateChanged(currentState);
    }
}

QVariantList JoystickSDL::detectAxisDrift(int threshold) const
{
    QVariantList driftingAxes;

    const int totalAxes = _gamepadAxes.length() + _nonGamepadAxes.length();
    for (int i = 0; i < totalAxes; ++i) {
        const int currentValue = _getAxisValue(i);

        // Check if axis is significantly off-center (not near 0)
        // Threshold default of 8000 is ~25% of full range
        if (qAbs(currentValue) > threshold) {
            QVariantMap axisInfo;
            axisInfo[QStringLiteral("axis")] = i;
            axisInfo[QStringLiteral("label")] = axisLabel(i);
            axisInfo[QStringLiteral("value")] = currentValue;
            axisInfo[QStringLiteral("percentage")] = qRound(qAbs(currentValue) * 100.0 / 32767.0);
            driftingAxes.append(axisInfo);
        }
    }

    return driftingAxes;
}
