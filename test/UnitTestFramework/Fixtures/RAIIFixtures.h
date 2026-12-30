#pragma once

#include <memory>

#include <QtCore/QByteArray>
#include <QtCore/QList>
#include <QtCore/QPointer>
#include <QtCore/QString>
#include <QtCore/QUrl>
#include <QtCore/QVariant>
#include <QtNetwork/QNetworkReply>

#include "MAVLinkEnums.h"
#include "MAVLinkMessageType.h"
#include "MavCommandQueue.h"
#include "ProcessFixtures.h"

class RunGuard;
class Fact;

/// @file
/// @brief RAII wrappers for test resources

namespace TestFixtures {

// ============================================================================
// NetworkReplyFixture - Lightweight fake QNetworkReply for helper tests
// ============================================================================

/// Fake QNetworkReply with configurable status/redirect/error/body data
class NetworkReplyFixture final : public QNetworkReply
{
public:
    explicit NetworkReplyFixture(const QUrl& url, QObject* parent = nullptr);
    ~NetworkReplyFixture() override;

    void setHttpStatus(int statusCode);
    void setRedirectTarget(const QUrl& target);
    void setNetworkError(QNetworkReply::NetworkError errorCode, const QString& message);
    void setContentType(const QString& contentType);
    void setContentLength(qint64 length);
    void setBody(const QByteArray& body, const QString& contentType = QString());

    void abort() override;

protected:
    qint64 readData(char* data, qint64 maxSize) override;

private:
    QByteArray _body;
    qint64 _readOffset = 0;
};

// ============================================================================
// SingleInstanceLockFixture - RAII wrapper for RunGuard lock ownership
// ============================================================================

class SingleInstanceLockFixture
{
public:
    explicit SingleInstanceLockFixture(const QString& lockKey, bool acquireOnCreate = true);
    ~SingleInstanceLockFixture();

    SingleInstanceLockFixture(const SingleInstanceLockFixture&) = delete;
    SingleInstanceLockFixture& operator=(const SingleInstanceLockFixture&) = delete;

    bool tryAcquire();
    void release();

    bool isLocked() const;
    QString key() const;

private:
    QString _lockKey;
    std::unique_ptr<RunGuard> _guard;
};

// ============================================================================
// LoggingCategoryFixture - RAII guard that enables a logging category
// ============================================================================

/// Enables a QGC logging category so its debug messages are captured, and restores it on destruction.
class LoggingCategoryFixture
{
public:
    explicit LoggingCategoryFixture(const QString& category);
    ~LoggingCategoryFixture();

    LoggingCategoryFixture(const LoggingCategoryFixture&) = delete;
    LoggingCategoryFixture& operator=(const LoggingCategoryFixture&) = delete;

private:
    QString _category;
    bool _wasEnabled;
};

// ============================================================================
// MavCommandAckTimeoutFixture - another MavCommandQueue ack timeout
// ============================================================================

/// Shortens the COMMAND_ACK timeout for tests whose outcome depends on at least one ack window
/// expiring (no ack, or ack only after a retry), so the retry/give-up path doesn't wait the full
/// production window, or lengthens it for tests which block the event loop, along with the wait for a
/// requested message. Restores the previous timings on destruction.
class MavCommandAckTimeoutFixture
{
public:
    static constexpr int kDefaultTimeoutMs = 500;

    explicit MavCommandAckTimeoutFixture(int timeoutMs = kDefaultTimeoutMs);
    ~MavCommandAckTimeoutFixture();

    MavCommandAckTimeoutFixture(const MavCommandAckTimeoutFixture&) = delete;
    MavCommandAckTimeoutFixture& operator=(const MavCommandAckTimeoutFixture&) = delete;

private:
    const MavCommandQueue::Timings _previousTimings = MavCommandQueue::timings;
};

}  // namespace TestFixtures
