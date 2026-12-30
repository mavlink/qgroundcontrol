#pragma once

#include <QtCore/QLoggingCategory>
#include <QtCore/QMap>
#include <QtCore/QSet>
#include <QtCore/QTime>
#include <QtCore/QTimer>
#include <QtCore/QTranslator>
#include <QtGui/QGuiApplication>

namespace QGCCommandLineParser {

struct CommandLineParseResult;

}

class QQmlApplicationEngine;
class QQuickWindow;
class QGCImageProvider;
class QGCApplication;
class QEvent;
class QPostEventList;
class QMetaMethod;
struct QMetaObject;

#if defined(qApp)
#undef qApp
#endif
#define qApp (static_cast<QGCApplication*>(QGuiApplication::instance()))

#if defined(qGuiApp)
#undef qGuiApp
#endif
#define qGuiApp (static_cast<QGCApplication*>(QGuiApplication::instance()))

/// null without a QGCApplication, as in unit tests that run with a bare QCoreApplication
#define qgcApp() QGCApplication::instance()

/// \brief The main application and management class.
///
class QGCApplication : public QGuiApplication
{
    Q_OBJECT

    /// Unit Test have access to creating and destroying singletons
    friend class UnitTest;

public:
    QGCApplication(int& argc, char* argv[], const QGCCommandLineParser::CommandLineParseResult& args);
    ~QGCApplication();

    static QGCApplication* instance() { return _instance; }

    bool bootTestPassed() const { return _bootTestPassed; }

    /// Returns true if Qt debug output should be logged to a file
    bool logOutput() const { return _logOutput; }

    /// Used to report a missing Parameter. Warning will be displayed to user. Method may be called
    /// multiple times.
    void reportMissingParameter(int componentId, const QString& name);

    /// @return true: Fake ui into showing mobile interface
    bool fakeMobile() const { return _fakeMobile; }

    void setLanguage();
    QQuickWindow* mainRootWindow();
    /// Works without an application object, counting from the first call then
    static uint64_t msecsSinceBoot();

    /// Registers the signal such that only the last duplicate signal added is left in the queue.
    void addCompressedSignal(const QMetaMethod& method);

    void removeCompressedSignal(const QMetaMethod& method);

    bool event(QEvent* e) final;

    static QString cachedParameterMetaDataFile();
    static QString cachedAirframeMetaDataFile();

    /// The application name of a test run. Settings and caches are stored under it, so the run neither uses the regular
    /// application's nor shares them with another test process.
    static QString testRunName(const QString& test);

    /// Removes the settings, configuration and cache of a test run, which the application name sets apart
    static void removeTestRunData();

public:
    /// Perform initialize which is common to both normal application running and unit tests.
    void init();
    void shutdown();

    /// Although public, these methods are internal and should only be called by UnitTest code
    QQmlApplicationEngine* qmlAppEngine() const { return _qmlAppEngine; }
    /// UI test harnesses create their own QML engine; registering it here lets app-level
    /// messaging (showAppMessage) reach the test's MainWindow. Pass nullptr on teardown.
    void setQmlAppEngine(QQmlApplicationEngine* engine)
    {
        _qmlAppEngine = engine;
        _mainRootWindow = nullptr;  // cached from the previous engine's root object
    }
    /// showRebootAppMessage() debounces repeat messages (2 min). Tests reset the
    /// debounce per-test so each one deterministically sees its own message.
    void resetRebootMessageDebounce() { _lastRebootMessageTime = QTime(); }

signals:
    void languageChanged(const QLocale& locale);

public slots:
    void qmlAttemptWindowClose();

    /// Get current language
    QLocale getCurrentLanguage() const { return _locale; }

    /// Show non-modal vehicle message to the user
    void showCriticalVehicleMessage(const QString& message);

    /// Show modal application message to the user
    void showAppMessage(const QString& message, const QString& title = QString());

    /// Show modal application message to the user about the need for a reboot. Multiple messages will be supressed if they occur
    /// one after the other.
    void showRebootAppMessage(const QString& message, const QString& title = QString());

    QGCImageProvider* qgcImageProvider();

private slots:
    /// Called when the delay timer fires to show the missing parameters warning
    void _missingParamsDisplay();
    void _showDelayedAppMessages();
    /// Runs the main window's shutdown sequence past its close checks, whose questions nobody may be there to answer:
    /// for a process that was told to terminate.
    void _closeWithoutConfirmation();

private:
    bool compressEvent(QEvent* event, QObject* receiver, QPostEventList* postedEvents) final;

    /// Logs where and as the settings say
    void _initLogging();

    /// Connects to the ADSB server while the settings have it enabled
    void _initADSB();

    bool _initVideo();

    bool _initQmlRootWindow();

    /// Speaks at the volume and the muted state of the settings
    void _initAudio();

    /// Initialize the application for normal application boot. Or in other words we are not going to run unit tests.
    void _initForNormalAppBoot();

    QObject* _rootQmlObject();
    bool _rebootMessageDebounced();

    static inline QGCApplication* _instance = nullptr;

    bool _simpleBootTest = false;
    bool _unitTestRun = false;                                             ///< true: runs unit tests, which start what they need themselves
    bool _fakeMobile = false;                                              ///< true: Fake ui into displaying mobile interface
    bool _logOutput = false;                                               ///< true: Log Qt debug output to file
    quint32 _systemId = 0;                                                 ///< MAVLink system ID, 0 means not set
    QTime _lastRebootMessageTime;                                          ///< showRebootAppMessage() debounce state

    static constexpr int _missingParamsDelayedDisplayTimerTimeout = 1000;  ///< Timeout to wait for next missing fact to come in before display
    QTimer _missingParamsDelayedDisplayTimer;                              ///< Timer use to delay missing fact display
    QList<QPair<int, QString>> _missingParams;                             ///< List of missing parameter component id:name

    QQmlApplicationEngine* _qmlAppEngine = nullptr;
    bool _settingsUpgraded = false;        ///< true: Settings format has been upgrade to new version
    QQuickWindow* _mainRootWindow = nullptr;
    QTranslator _qgcTranslatorSourceCode;  ///< translations for source code C++/Qml
    QTranslator _qgcTranslatorQtLibs;      ///< tranlsations for Qt libraries
    QLocale _locale;
    bool _error = false;
    bool _showErrorsInToolbar = false;
    bool _videoManagerInitialized = false;
    bool _bootTestPassed = true;

    QList<QPair<QString /* title */, QString /* message */>> _delayedAppMessages;

    class CompressedSignalList
    {
    public:
        CompressedSignalList() {}
        void add(const QMetaMethod& method);
        void remove(const QMetaMethod& method);
        bool contains(const QMetaObject* metaObject, int signalIndex);

    private:
        /// Returns a signal index that is can be compared to QMetaCallEvent.signalId
        static int _signalIndex(const QMetaMethod& method);

        QMap<const QMetaObject*, QSet<int>> _signalMap;

        Q_DISABLE_COPY(CompressedSignalList)
    };

    CompressedSignalList _compressedSignals;

    const QString _settingsVersionKey = QStringLiteral("SettingsVersion");  ///< Settings key which hold settings version

    const QString _qgcImageProviderId = QStringLiteral("QGCImages");
};

Q_DECLARE_LOGGING_CATEGORY(QGCAppMessageLog)
