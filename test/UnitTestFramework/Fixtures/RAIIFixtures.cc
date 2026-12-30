#include "RAIIFixtures.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <memory>

#include <QtCore/QCoreApplication>
#include <QtNetwork/QNetworkRequest>

#include "AppSettings.h"
#include "Fact.h"
#include "QGCLoggingCategoryManager.h"
#include "QGCMAVLink.h"
#include "RunGuard.h"
#include "SettingsManager.h"

namespace TestFixtures {

// ============================================================================
// NetworkReplyFixture Implementation
// ============================================================================

NetworkReplyFixture::NetworkReplyFixture(const QUrl& url, QObject* parent)
    : QNetworkReply(parent)
{
    setUrl(url);
    open(QIODevice::ReadOnly | QIODevice::Unbuffered);
    setFinished(true);
    setHeader(QNetworkRequest::ContentLengthHeader, 0);
}

NetworkReplyFixture::~NetworkReplyFixture() = default;

void NetworkReplyFixture::setHttpStatus(int statusCode)
{
    setAttribute(QNetworkRequest::HttpStatusCodeAttribute, statusCode);
}

void NetworkReplyFixture::setRedirectTarget(const QUrl& target)
{
    setAttribute(QNetworkRequest::RedirectionTargetAttribute, target);
}

void NetworkReplyFixture::setNetworkError(QNetworkReply::NetworkError errorCode, const QString& message)
{
    setError(errorCode, message);
}

void NetworkReplyFixture::setContentType(const QString& contentType)
{
    if (contentType.isEmpty()) {
        setHeader(QNetworkRequest::ContentTypeHeader, QVariant());
        return;
    }

    setHeader(QNetworkRequest::ContentTypeHeader, contentType);
}

void NetworkReplyFixture::setContentLength(qint64 length)
{
    setHeader(QNetworkRequest::ContentLengthHeader, length);
}

void NetworkReplyFixture::setBody(const QByteArray& body, const QString& contentType)
{
    _body = body;
    _readOffset = 0;
    setContentLength(_body.size());

    if (!contentType.isEmpty()) {
        setContentType(contentType);
    }
}

void NetworkReplyFixture::abort() {}

qint64 NetworkReplyFixture::readData(char* data, qint64 maxSize)
{
    if (maxSize <= 0) {
        return 0;
    }

    if (_readOffset >= _body.size()) {
        return -1;
    }

    const qint64 remaining = _body.size() - _readOffset;
    const qint64 toCopy = qMin(maxSize, remaining);
    std::memcpy(data, _body.constData() + _readOffset, static_cast<size_t>(toCopy));
    _readOffset += toCopy;
    return toCopy;
}

// ============================================================================
// SingleInstanceLockFixture Implementation
// ============================================================================

SingleInstanceLockFixture::SingleInstanceLockFixture(const QString& lockKey, bool acquireOnCreate)
    : _lockKey(lockKey)
    , _guard(std::make_unique<RunGuard>(lockKey))
{
    if (acquireOnCreate) {
        (void) tryAcquire();
    }
}

SingleInstanceLockFixture::~SingleInstanceLockFixture()
{
    release();
}

bool SingleInstanceLockFixture::tryAcquire()
{
    return _guard && _guard->tryToRun();
}

void SingleInstanceLockFixture::release()
{
    if (_guard && _guard->isLocked()) {
        _guard->release();
    }
}

bool SingleInstanceLockFixture::isLocked() const
{
    return _guard && _guard->isLocked();
}

QString SingleInstanceLockFixture::key() const
{
    return _lockKey;
}

// ============================================================================
// MavCommandAckTimeoutFixture Implementation
// ============================================================================

MavCommandAckTimeoutFixture::MavCommandAckTimeoutFixture(int timeoutMs)
{
    MavCommandQueue::timings.ackTimeout = std::chrono::milliseconds(timeoutMs);
    MavCommandQueue::timings.messageWait = std::max(MavCommandQueue::timings.messageWait, MavCommandQueue::timings.ackTimeout);
}

MavCommandAckTimeoutFixture::~MavCommandAckTimeoutFixture()
{
    MavCommandQueue::timings = _previousTimings;
}

// ============================================================================
// LoggingCategoryFixture Implementation
// ============================================================================

LoggingCategoryFixture::LoggingCategoryFixture(const QString& category)
    : _category(category)
    , _wasEnabled(QGCLoggingCategoryManager::instance()->isCategoryEnabled(category))
{
    if (!_wasEnabled) {
        QGCLoggingCategoryManager::instance()->setCategoryEnabled(_category, true);
    }
}

LoggingCategoryFixture::~LoggingCategoryFixture()
{
    if (!_wasEnabled) {
        QGCLoggingCategoryManager::instance()->setCategoryEnabled(_category, false);
    }
}

}  // namespace TestFixtures
