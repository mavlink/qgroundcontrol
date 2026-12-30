#pragma once

#include <cstring>
#include <functional>

#include <QtCore/QByteArray>
#include <QtCore/QList>
#include <QtCore/QTimer>
#include <QtCore/QUrl>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>

/// What a server answers one request
struct CannedAnswer
{
    QByteArray body = QByteArray();
    QNetworkReply::NetworkError error = QNetworkReply::NoError;
    int httpStatus = 0;                    ///< 0: no answer of the server, or one of no interest
    QByteArray retryAfter = QByteArray();  ///< the Retry-After header, none if empty
};

/// Serves a canned answer asynchronously; held replies stay open until finished
/// manually (stale-reply race testing)
class CannedNetworkReply : public QNetworkReply
{
public:
    CannedNetworkReply(const QNetworkRequest& request, const CannedAnswer& answer, QObject* parent, bool hold = false)
        : QNetworkReply(parent)
        , _body(answer.body)
        , _error(answer.error)
    {
        if (answer.httpStatus != 0) {
            setAttribute(QNetworkRequest::HttpStatusCodeAttribute, answer.httpStatus);
        }
        if (!answer.retryAfter.isEmpty()) {
            setRawHeader(QByteArrayLiteral("Retry-After"), answer.retryAfter);
        }
        setRequest(request);
        setOperation(QNetworkAccessManager::GetOperation);
        (void) open(ReadOnly);
        if (!hold) {
            QTimer::singleShot(0, this, &CannedNetworkReply::finishNormally);
        }
    }

    void finishNormally()
    {
        if (_error != NoError) {
            setError(_error, QStringLiteral("canned error"));
            emit errorOccurred(_error);
        }
        setFinished(true);
        emit finished();
    }

    /// Late abort-error delivery: models a cancelled reply whose queued
    /// finished emission lands after cancelRequest returned
    void finishAsAborted()
    {
        setError(OperationCanceledError, QStringLiteral("canned abort"));
        emit errorOccurred(OperationCanceledError);
        setFinished(true);
        emit finished();
    }

    void abort() final {}

    qint64 bytesAvailable() const final { return (_body.size() - _offset) + QNetworkReply::bytesAvailable(); }

protected:
    qint64 readData(char* data, qint64 maxSize) final
    {
        const qint64 n = qMin<qint64>(maxSize, _body.size() - _offset);
        if (n <= 0) {
            return (_offset >= _body.size()) ? -1 : 0;
        }
        (void) memcpy(data, _body.constData() + _offset, static_cast<size_t>(n));
        _offset += n;
        return n;
    }

private:
    const QByteArray _body;
    const NetworkError _error;
    qint64 _offset = 0;
};

/// Counts requests and serves the configured body (empty body = network error)
class CannedNetworkAccessManager : public QNetworkAccessManager
{
public:
    using QNetworkAccessManager::QNetworkAccessManager;

    QByteArray body;
    /// When set, the body of each reply in place of \a body: empty for the tiles that are out of reach
    std::function<QByteArray(const QUrl&)> bodyForUrl;
    QList<CannedAnswer> answers;         ///< served one a request, in order, before \a body
    int requestCount = 0;
    QUrl lastUrl;                        ///< of the most recent request
    QList<QUrl> requests;                ///< of every request, in order
    bool holdReplies = false;            ///< replies stay open until finished manually
    QList<CannedNetworkReply*> replies;  ///< creation order, only tracked while holding

protected:
    QNetworkReply* createRequest(Operation, const QNetworkRequest& request, QIODevice*) final
    {
        requestCount++;
        lastUrl = request.url();
        requests.append(request.url());
        CannedAnswer answer;
        if (!answers.isEmpty()) {
            answer = answers.takeFirst();
        } else {
            answer.body = bodyForUrl ? bodyForUrl(request.url()) : body;
            answer.error = answer.body.isEmpty() ? QNetworkReply::ContentNotFoundError : QNetworkReply::NoError;
        }
        CannedNetworkReply* const reply = new CannedNetworkReply(request, answer, this, holdReplies);
        if (holdReplies) {
            replies.append(reply);
        }
        return reply;
    }
};
