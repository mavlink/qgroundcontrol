#pragma once

#include <QtCore/QObject>
#include <QtQmlIntegration/qqmlintegration.h>

/// \brief This Qml control is used to return screen parameters
///
class ScreenToolsController : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // clang-format off
    Q_PROPERTY(bool    isAndroid         READ isAndroid         CONSTANT)
    Q_PROPERTY(bool    isiOS             READ isiOS             CONSTANT)
    Q_PROPERTY(bool    isMobile          READ isMobile          CONSTANT)
    Q_PROPERTY(bool    fakeMobile        READ fakeMobile        CONSTANT)
    Q_PROPERTY(bool    isDebug           READ isDebug           CONSTANT)
    Q_PROPERTY(bool    isMacOS           READ isMacOS           CONSTANT)
    Q_PROPERTY(bool    isLinux           READ isLinux           CONSTANT)
    Q_PROPERTY(bool    isWindows         READ isWindows         CONSTANT)
    Q_PROPERTY(bool    isSerialAvailable READ isSerialAvailable CONSTANT)
    Q_PROPERTY(bool    hasTouch          READ hasTouch          CONSTANT)
    Q_PROPERTY(QString iOSDevice         READ iOSDevice         CONSTANT)
    Q_PROPERTY(QString fixedFontFamily   READ fixedFontFamily   CONSTANT)
    Q_PROPERTY(QString normalFontFamily  READ normalFontFamily  CONSTANT)
    // clang-format on

public:
    explicit ScreenToolsController(QObject* parent = nullptr);
    ~ScreenToolsController();

    /// Returns current mouse position
    Q_INVOKABLE static int mouseX();
    Q_INVOKABLE static int mouseY();

    // QFontMetrics::descent for default font
    Q_INVOKABLE static double defaultFontDescent(int pointSize);

    /// Default font size, within 11 to 14 points, which gives text the same physical height on Android screens. Android
    /// scales point sizes by its density setting, which on some devices is well above or below the real density of the
    /// screen.
    ///     @param pixelDensity Device independent pixels per millimeter of the screen
    Q_INVOKABLE static int androidFontPointSize(double pixelDensity);

#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
    static bool isMobile() { return true; }
#else
    static bool isMobile() { return fakeMobile(); }
#endif

    /// Shows the mobile interface on a desktop. Set before QML reads it.
    static bool fakeMobile() { return _fakeMobile; }
    static void setFakeMobile(bool fakeMobile) { _fakeMobile = fakeMobile; }

#if defined(Q_OS_ANDROID)
    static bool isAndroid() { return true; }
    static bool isiOS() { return false; }
    static bool isLinux() { return false; }
    static bool isMacOS() { return false; }
    static bool isWindows() { return false; }
#elif defined(Q_OS_IOS)
    static bool isAndroid() { return false; }
    static bool isiOS() { return true; }
    static bool isLinux() { return false; }
    static bool isMacOS() { return false; }
    static bool isWindows() { return false; }
#elif defined(Q_OS_MACOS)
    static bool isAndroid() { return false; }
    static bool isiOS() { return false; }
    static bool isLinux() { return false; }
    static bool isMacOS() { return true; }
    static bool isWindows() { return false; }
#elif defined(Q_OS_LINUX)
    static bool isAndroid() { return false; }
    static bool isiOS() { return false; }
    static bool isLinux() { return true; }
    static bool isMacOS() { return false; }
    static bool isWindows() { return false; }
#elif defined(Q_OS_WIN)
    static bool isAndroid() { return false; }
    static bool isiOS() { return false; }
    static bool isLinux() { return false; }
    static bool isMacOS() { return false; }
    static bool isWindows() { return true; }
#else
    static bool isAndroid() { return false; }
    static bool isiOS() { return false; }
    static bool isLinux() { return false; }
    static bool isMacOS() { return false; }
    static bool isWindows() { return false; }
#endif

#if defined(QGC_NO_SERIAL_LINK)
    static bool isSerialAvailable() { return false; }
#else
    static bool isSerialAvailable() { return true; }
#endif

#ifdef QT_DEBUG
    static bool isDebug() { return true; }
#else
    static bool isDebug() { return false; }
#endif

    static bool hasTouch();
    static QString iOSDevice();
    static QString fixedFontFamily();
    static QString normalFontFamily();

private:
    static inline bool _fakeMobile = false;
};
