#include "ProcessFixtures.h"

#include <utility>

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QSemaphore>
#include <QtCore/QStandardPaths>
#include <QtCore/QThreadPool>
#include <QtCore/QtEnvironmentVariables>

#include "TestTimeout.h"

namespace TestFixtures {

// ============================================================================
// EnvVarFixture Implementation
// ============================================================================

EnvVarFixture::EnvVarFixture(const char* name)
    : _name(name)
    , _wasSet(qEnvironmentVariableIsSet(name))
{
    if (_wasSet) {
        _value = qgetenv(name);
    }
}

EnvVarFixture::~EnvVarFixture()
{
    if (!_name) {
        return;  // moved-from
    }
    if (_wasSet) {
        qputenv(_name, _value);
    } else {
        qunsetenv(_name);
    }
}

EnvVarFixture::EnvVarFixture(EnvVarFixture&& other) noexcept
    : _name(other._name)
    , _value(std::move(other._value))
    , _wasSet(other._wasSet)
{
    other._name = nullptr;
}

// ============================================================================
// TempLocationFixture Implementation
// ============================================================================

#ifdef Q_OS_WIN
static constexpr const char* kTempVariable = "TMP";
#else
static constexpr const char* kTempVariable = "TMPDIR";
#endif

TempLocationFixture::TempLocationFixture(const QString& dirPath)
    : _restore(kTempVariable)
{
    if (!qputenv(kTempVariable, QFile::encodeName(dirPath)) || (QFileInfo(QDir::tempPath()).canonicalFilePath() != QFileInfo(dirPath).canonicalFilePath())) {
        return;
    }
    // On macOS, test mode moves this one below the home folder, to a path that does not exist
    const QString path = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    _created = !QDir(path).exists();
    if (QDir().mkpath(path)) {
        _path = path;
    }
}

TempLocationFixture::~TempLocationFixture()
{
    if (_created && !_path.isEmpty()) {
        (void) QDir(_path).removeRecursively();
    }
}

// ============================================================================
// ThreadPoolBlocker Implementation
// ============================================================================

ThreadPoolBlocker::ThreadPoolBlocker(QThreadPool* pool)
    : _letGo(std::make_shared<QSemaphore>())
{
    if (pool == nullptr) {
        pool = QThreadPool::globalInstance();
    }
    _threadCount = pool->maxThreadCount();
    const auto busy = std::make_shared<QSemaphore>();
    for (int thread = 0; thread < _threadCount; ++thread) {
        pool->start([busy, letGo = _letGo]() {
            busy->release();
            letGo->acquire();
        });
    }
    _blocking = busy->tryAcquire(_threadCount, TestTimeout::mediumMs());
}

ThreadPoolBlocker::~ThreadPoolBlocker()
{
    release();
}

void ThreadPoolBlocker::release()
{
    if (_letGo) {
        _letGo->release(_threadCount);
        _letGo.reset();
    }
}

}  // namespace TestFixtures
