#pragma once

#include <memory>

#include <QtCore/QByteArray>
#include <QtCore/QString>

class QSemaphore;
class QThreadPool;

/// @file
/// @brief RAII guards for state that the whole test process shares: environment variables and the thread
/// pools. They need nothing of the application, so the portable test executables use them too.

namespace TestFixtures {

// ============================================================================
// EnvVarFixture - RAII guard for environment variable save/restore
// ============================================================================

/// RAII guard that saves an environment variable on construction and restores it on destruction.
class EnvVarFixture
{
public:
    explicit EnvVarFixture(const char* name);
    ~EnvVarFixture();

    EnvVarFixture(EnvVarFixture&& other) noexcept;

    EnvVarFixture(const EnvVarFixture&) = delete;
    EnvVarFixture& operator=(const EnvVarFixture&) = delete;
    EnvVarFixture& operator=(EnvVarFixture&&) = delete;

private:
    const char* _name;
    QByteArray _value;
    bool _wasSet;
};

// ============================================================================
// TempLocationFixture - RAII guard that moves the temporary directory
// ============================================================================

/// Moves the temporary directory, so that a test can check the files left there while other tests run
class TempLocationFixture
{
public:
    /// @param dirPath Existing directory to use, UnitTestBase::tempDirPath() for one that is cleaned up
    explicit TempLocationFixture(const QString& dirPath);
    ~TempLocationFixture();

    /// QStandardPaths::TempLocation, which on macOS is not QDir::tempPath() in test mode. Empty if the move failed
    QString path() const { return _path; }

private:
    EnvVarFixture _restore;
    QString _path;
    bool _created = false;
};

// ============================================================================
// ThreadPoolBlocker - RAII wrapper that holds back work on a thread pool
// ============================================================================

/// RAII fixture that occupies every thread of a thread pool until release() or destruction. Work started on it
/// meanwhile waits for a thread, so a test can hold it back without a timing assumption.
class ThreadPoolBlocker
{
public:
    /// Returns once every thread is occupied, or after TestTimeout::mediumMs(): check isBlocking()
    /// @param pool The pool to occupy, QThreadPool::globalInstance() if null
    explicit ThreadPoolBlocker(QThreadPool* pool = nullptr);
    ~ThreadPoolBlocker();

    ThreadPoolBlocker(const ThreadPoolBlocker&) = delete;
    ThreadPoolBlocker& operator=(const ThreadPoolBlocker&) = delete;

    /// Whether every thread of the pool was occupied
    bool isBlocking() const { return _blocking; }

    /// Let the threads go
    void release();

private:
    std::shared_ptr<QSemaphore> _letGo;
    int _threadCount = 0;
    bool _blocking = false;
};

}  // namespace TestFixtures
