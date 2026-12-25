# QGroundControl Coding Style Guide

This document describes the coding conventions for QGroundControl. For the canonical AI-agent
workflow entry point (golden rules, build/test commands, project structure), see [AGENTS.md](AGENTS.md).

For complete worked examples, see the reference files:

- [CodingStyle.h](tools/coding-style/CodingStyle.h) - C++ header example
- [CodingStyle.cc](tools/coding-style/CodingStyle.cc) - C++ implementation example
- [CodingStyle.qml](tools/coding-style/CodingStyle.qml) - QML example

## Contents

- [General](#general)
- [Comments](#comments)
- [Naming Conventions](#naming-conventions)
- [C++ Style](#c-style)
  - [Namespaces](#namespaces)
  - [Headers](#headers)
  - [Class Declaration Order](#class-declaration-order)
  - [Constructor Initializer Lists](#constructor-initializer-lists)
  - [Modern C++ (C++20)](#modern-c-c20)
  - [Defensive Coding](#defensive-coding)
  - [Logging](#logging)
- [Qt6 / QML Integration](#qt6--qml-integration)
  - [Exposing C++ to QML](#exposing-c-to-qml)
  - [Signal Emission](#signal-emission)
  - [QML File Structure](#qml-file-structure)
  - [QML Guidelines](#qml-guidelines)
  - [Connections Syntax (Qt6)](#connections-syntax-qt6)
- [Common Pitfalls](#common-pitfalls)
  - [Examples](#examples)
- [Formatting Tools](#formatting-tools)
- [Additional Resources](#additional-resources)

## General

- **Indentation**: 4 spaces (no tabs)
- **Line endings**: LF (Unix-style)
- **File encoding**: UTF-8
- **Max line length**: 180 columns for C++, QML, and CMake. Break shorter lines when it improves readability;
  formatters may leave lines longer when they cannot wrap them.
  - **C++**: `.clang-format` sets the limit. Protect intentional formatting with `// clang-format off` and
    `// clang-format on` when clang-format would otherwise remove it.
  - **QML**: `.qmlformat.ini` sets the limit for qmlformat, whose check is currently manual.
  - **CMake**: `tools/configs/cmake-format.yaml` sets the limit. Protect intentional formatting with
    `# cmake-format: off` and `# cmake-format: on` when needed.
- **Avoid overengineering**: Prefer the smallest focused solution that satisfies current requirements.
  Do not add abstractions, extensibility, or speculative handling without a concrete need.

## Comments

Write comments that earn their place. Prefer self-documenting code — clear names and small functions —
over narration.

- **Only when non-obvious.** Comment the *why* (intent, trade-offs, non-obvious constraints, links to
  a spec or bug), not the *what* the code already states. Delete comments that just restate the code.
- **Keep them concise.** A short phrase beats a paragraph. Update or remove comments when the code
  changes so they never go stale.
- **Doxygen `///`** for public class/API docs in headers (see [Headers](#headers)); skip redundant
  member-by-member narration.

## Naming Conventions

| Element | Convention | Example |
| --------- | ------------ | --------- |
| Classes | PascalCase | `VehicleManager` |
| Methods/Functions | camelCase | `getActiveVehicle()` |
| Variables | camelCase | `activeVehicle` |
| Private members | _leadingUnderscore | `_vehicleList` |
| Constants | UPPER_SNAKE_CASE | `MAX_RETRY_COUNT` |
| Enums | PascalCase (scoped) | `enum class FlightMode` |
| Files | ClassName.h/.cc | `Vehicle.h`, `Vehicle.cc` |

## C++ Style

### Namespaces

Do not indent namespace contents. clang-format surrounds namespace bodies with blank lines, except
around directly nested namespaces and empty namespaces.

### Headers

```cpp
#pragma once

// System headers first
#include <algorithm>
#include <span>

// Third-party library headers second (GStreamer, GLib, FFmpeg, ...)
#include <gst/gst.h>

// Qt headers third (use full paths)
#include <QtCore/QObject>
#include <QtCore/QString>

// Project headers last
#include "Vehicle.h"
```

### Class Declaration Order

```cpp
class MyClass : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(...)

public:
    // Constructors/destructor
    // Enums
    // Public methods
    // Getters/setters

signals:
    // Signals

public slots:
    // Public slots (only if connected externally)

protected:
    // Protected members (only for base classes)

private slots:
    // Private slots

private:
    // Private methods (prefixed with _)
    // Private members (prefixed with _)
};
```

### Constructor Initializer Lists

Put each base-class or member initializer on its own line, even when several would fit on one line.
Start the list on the line after the constructor signature with `:`, indented four spaces. Start each
subsequent initializer with `,` aligned with the colon, as in
[`CameraMetaData::CameraMetaData`](src/Camera/CameraMetaData.cc). Keep initializers in declaration order.
When the constructor parameter list spans multiple lines, put one parameter on each line and align
continuation parameters with the first parameter.

```cpp
MyClass::MyClass(const QString& name,
                 int timeout,
                 QObject* parent)
    : QObject(parent)
    , _name(name)
    , _timeout(timeout)
{
}
```

### Modern C++ (C++20)

QGroundControl uses C++20. Prefer modern features:

```cpp
// Use [[nodiscard]] for functions with important return values
[[nodiscard]] bool isValid() const;

// Use std::string_view for read-only string parameters (non-Qt code)
bool validate(std::string_view input);

// Use std::span instead of pointer + size
void processData(std::span<const int> data);

// Use ranges for cleaner algorithms
auto filtered = data | std::views::filter([](int n) { return n > 0; });

// Use designated initializers for structs
Config config{.timeout = 30, .retries = 3};

// Use constexpr for compile-time constants
static constexpr int MaxRetries = 5;
```

### Defensive Coding

Always use braces (`{}`) for `if`, `else if`, `else`, `for`, and `while` bodies, even when the body
contains only one statement. Put the body on separate lines. clang-format inserts missing braces, but
its changes require review because it does not have complete semantic information. Align `case` and
`default` labels with their `switch`.

```cpp
// Always null-check pointers
Vehicle* vehicle = _manager->activeVehicle();
if (!vehicle) {
    qCWarning(MyLog) << "No active vehicle";
    return;
}

// Validate inputs early
if (param.isEmpty()) {
    return;
}

// Avoid Q_ASSERT in production - use defensive checks instead
// Q_ASSERT is removed in release builds
```

### Logging

- `qCDebug` - general logging, only displayed when the category is turned on. Use this instead of `qCInfo`.
- `qCWarning` - handled-but-unusual error flows (e.g. vehicle failed to respond to a request). Always displayed.
- `qCCritical` - indicates a coding error (e.g. a `Fact` using an unsupported type). Always displayed, and fails
  unit tests when hit.
- Never use uncategorized logging (`qDebug()`).
- Don't prefix messages with the function/method name - the logging formatter already includes it.
- When logging multiple values, stream each on its own line, aligned under the first operand.

```cpp
// Declare in header
Q_DECLARE_LOGGING_CATEGORY(MyComponentLog)

// Define in source (use QGC macro for runtime configuration); name it "<Area>.<Class>"
QGC_LOGGING_CATEGORY(MyComponentLog, "Vehicle.MyComponent")

qCDebug(MyComponentLog) << "download(): fromURI:" << fromURI; // Wrong - redundant function name prefix
qCDebug(MyComponentLog) << "fromURI:" << fromURI;             // Correct

qCDebug(MyComponentLog) << "fromCompId:" << fromCompId
                        << "fromURI:" << fromURI
                        << "toDir:" << toDir
                        << "fileName:" << fileName;

qCWarning(MyComponentLog) << "Warning message";
qCCritical(MyComponentLog) << "Internal Error: ...";

qDebug() << "..."; // Wrong - never use uncategorized logging
```

## Qt6 / QML Integration

### Exposing C++ to QML

Keep each `Q_PROPERTY` on one line, even if it exceeds the line limit. Manually align property type,
name, and attribute columns within each block, and protect the block with `// clang-format off` and
`// clang-format on`. Put `CONSTANT` properties first, followed by a blank line and the other
properties; align each group independently. Leave a blank line before and after the protected block,
except immediately after an access label.
Prefer short comments after the declaration; longer explanations may go immediately above it.
`Q_PROPERTY` declarations inside preprocessor macros are excluded from this rule. Keep comments with
their properties, and check property-order dependencies before moving declarations: reordering changes
Qt meta-object property indices.

```cpp
class MyClass : public QObject
{
    Q_OBJECT
    QML_ELEMENT                    // For QML-creatable types
    QML_UNCREATABLE("C++ only")    // For C++-only instantiation
    QML_SINGLETON                  // For singletons

    Q_MOC_INCLUDE("Vehicle.h")     // For forward-declared types in Q_PROPERTY

    // clang-format off
    Q_PROPERTY(Vehicle* vehicle READ vehicle CONSTANT)

    Q_PROPERTY(int value READ value WRITE setValue NOTIFY valueChanged)
    // clang-format on

};
```

### Signal Emission

```cpp
void MyClass::setValue(int newValue)
{
    if (_value != newValue) {
        _value = newValue;
        emit valueChanged(_value);  // Always emit when property changes
    }
}
```

### QML File Structure

```qml
import QtQuick
import QtQuick.Controls

import QGroundControl
import QGroundControl.Controls

Item {
    // 1. id
    id: root

    // 2. Public properties
    property int myProperty: 0

    // 3. Private properties (underscore prefix)
    readonly property bool _isValid: myProperty > 0

    // 4. Signals
    signal clicked()

    // 5. Functions
    function doSomething() { }

    // 6. Object properties (width, height, anchors, inherited properties)
    width: ScreenTools.defaultFontPixelHeight * 10

    // 7. Visual children
    QGCButton {
        text: qsTr("Click Me")
        onClicked: root.clicked()
    }

    // 8. Connections (use function syntax)
    Connections {
        target: someObject
        function onSignalName() { }  // NOT: onSignalName: { }
    }

    // 9. Component.onCompleted
    Component.onCompleted: { }
}
```

This follows the [Qt QML Coding Conventions](https://doc.qt.io/qt-6/qml-codingconventions.html) order.

### QML Guidelines

- **No hardcoded sizes**: Use `ScreenTools.defaultFontPixelHeight/Width`
- **No hardcoded colors**: Use `QGCPalette` for theming
- **Use QGC controls**: `QGCButton`, `QGCLabel`, `QGCTextField`, etc.
- **Translations**: Wrap user-visible strings with `qsTr()`
- **Null checks**: Always check `_activeVehicle` before use

### Connections Syntax (Qt6)

```qml
// CORRECT - Qt6 function syntax
Connections {
    target: vehicle
    function onArmedChanged() {
        console.log("Armed state changed")
    }
}

// DEPRECATED - Old Qt5 syntax (the qmllint pre-commit hook warns)
Connections {
    target: vehicle
    onArmedChanged: { }  // Don't use this
}
```

## Common Pitfalls

1. **Assuming single vehicle** - Always null-check `activeVehicle()`
2. **Accessing Facts before ready** - Wait for `ParameterManager::parametersReady` (`parametersReadyChanged`)
3. **Bypassing FirmwarePlugin** - Use plugin for firmware-specific behavior
4. **Using Q_ASSERT in production** - Use defensive checks instead
5. **Mixing cookedValue/rawValue** - Understand the difference
6. **Hardcoded QML sizes/colors** - Use ScreenTools and QGCPalette
7. **Unity-unsafe `.cc` files** - CI compiles QGC sources in unity batches (`Linux-coverage`, `Linux-sanitizers`
   and `iOS-simulator` presets), so file-local names (anonymous namespace or `static`) must not repeat across files
   and project namespaces must not be opened with a file-scope `using namespace`; otherwise mark the file
   `SKIP_UNITY_BUILD_INCLUSION` and reproduce with `-DQGC_UNITY_BUILD=ON`

### Examples

```cpp
// Always null-check vehicle
Vehicle* vehicle = MultiVehicleManager::instance()->activeVehicle();
if (!vehicle) {
    return;
}

// Access parameters via Fact System. getParameter() never returns null: a missing parameter is
// reported and yields a default Fact. Check parameterExists() first when the parameter may be
// absent on this firmware/vehicle.
ParameterManager* paramMgr = vehicle->parameterManager();
if (paramMgr->parameterExists(ParameterManager::defaultComponentId, "PARAM_NAME")) {
    paramMgr->getParameter(ParameterManager::defaultComponentId, "PARAM_NAME")->setCookedValue(newValue);
}
```

```qml
// QML vehicle access
property var vehicle: QGroundControl.multiVehicleManager.activeVehicle
enabled: vehicle && vehicle.armed
```

## Formatting Tools

Tool configuration:

- `.clang-format` - C++ formatting (the pre-commit hook checks whole selected files; `just format`/`format-fix` use changed regions)
- `.clang-tidy` - C++ static analysis (`just analyze`)
- `ruff.toml` - Python linting and formatting (the report-only `ruff-check` and `ruff-format` hooks; `just format-fix-python` applies the fixes)
- `.qmlformat.ini` - QML formatting (`qmlformat`; the manual-stage `qmlformat` hook reports differences)
- `.qmllint.ini` - QML linting (the `qmllint` pre-commit hook)
- `.editorconfig` - Editor settings (the `editorconfig-checker` hook enforces them)
- `tools/coding-style/CodingStyle.h`/`.cc` - Reference examples; the `clang-format-coding-style` hook checks them in full whenever `.clang-format`, `tools/uv.lock`, or those files change

Do not run a formatter over an entire existing file as part of an otherwise focused change. Format only
the lines or regions you modify and preserve the surrounding style; whole-file formatting creates unrelated
diffs that make contributions harder to review. Put intentional broad formatting changes in a dedicated
commit or pull request. Whole-file formatting is appropriate for new files.

For tabular data and aligned declarations where columns aid readability, align the columns manually and
surround the block with `// clang-format off` and `// clang-format on`.

Run the pre-commit hooks in [.pre-commit-config.yaml](.pre-commit-config.yaml) with `just lint`; see
[tools/README.md](tools/README.md) for all commands.

## Additional Resources

- [Qt 6 Documentation](https://doc.qt.io/qt-6/)
- [QGroundControl Dev Guide](https://dev.qgroundcontrol.com/)
- [MAVLink Protocol](https://mavlink.io/)
