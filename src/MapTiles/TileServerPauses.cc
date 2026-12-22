#include "TileServerPauses.h"

#include <algorithm>
#include <utility>

#include <QtCore/QApplicationStatic>
#include <QtCore/QDateTime>
#include <QtNetwork/QHttpHeaders>
#include <QtNetwork/QNetworkReply>

#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(TileServerPausesLog, "MapTiles.TileServerPauses")

Q_APPLICATION_STATIC(TileServerPauses, tileServerPausesInstance);

namespace {

constexpr int kHttpTooManyRequests = 429;
constexpr int kHttpServiceUnavailable = 503;

#ifdef QGC_UNITTEST_BUILD
TileServerPauses* tileServerPausesForTest = nullptr;
#endif

int tileReplyHttpStatus(const QNetworkReply* reply)
{
    return reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
}

}  // namespace

TileServerPauses* TileServerPauses::instance()
{
#ifdef QGC_UNITTEST_BUILD
    if (tileServerPausesForTest) {
        return tileServerPausesForTest;
    }
#endif
    return tileServerPausesInstance();
}

#ifdef QGC_UNITTEST_BUILD
void TileServerPauses::setInstanceForTest(TileServerPauses* pauses)
{
    tileServerPausesForTest = pauses;
}
#endif

TileServerPauses::TileServerPauses(RuntimeScheduler* scheduler, QObject* parent)
    : QObject(parent)
    , _scheduler(RuntimeScheduler::orDefault(scheduler, this))
{}

TileServerPauses::~TileServerPauses() = default;

bool TileServerPauses::hold(const QString& mapType, QObject* context, std::function<bool()> ask)
{
    const auto pause = _pauses.find(mapType);
    if ((pause == _pauses.end()) || (pause->task == 0)) {
        return false;
    }
    pause->held.append(Held{context, std::move(ask)});
    return true;
}

bool TileServerPauses::paused(const QString& mapType) const
{
    const auto pause = _pauses.constFind(mapType);
    return (pause != _pauses.cend()) && (pause->task != 0) && !pause->releasing;
}

bool TileServerPauses::replyFinished(const QString& mapType, const QNetworkReply* reply)
{
    const int status = tileReplyHttpStatus(reply);
    const std::optional<std::chrono::seconds> retryAfter = _retryAfter(reply);
    if ((status != kHttpTooManyRequests) && ((status != kHttpServiceUnavailable) || !retryAfter)) {
        const auto pause = _pauses.find(mapType);
        if ((pause != _pauses.end()) && (reply->error() == QNetworkReply::NoError)) {
            pause->length = std::chrono::seconds{0};
        }
        return false;
    }

    std::chrono::seconds length = std::clamp(retryAfter.value_or(kDefaultPause), kMinPause, kMaxPause);
    const bool alreadyPaused = paused(mapType);
    Pause& pause = _pauses[mapType];
    if (!alreadyPaused) {
        length = std::min(std::max(length, 2 * pause.length), kMaxPause);
        qCWarning(TileServerPausesLog) << "the server of" << mapType << "asked to wait (http" << status << "): no tile is asked of it for" << length.count() << "s";
    }
    // An answer to a request made before the pause can lengthen it, but is not another refusal
    const quint64 untilUs = _scheduler->nowUs() + static_cast<quint64>(std::chrono::microseconds(length).count());
    if (!alreadyPaused || (untilUs > pause.untilUs)) {
        pause.length = length;
        pause.untilUs = untilUs;
        pause.releasing = false;
        _schedule(mapType, length);
    }
    return true;
}

void TileServerPauses::_schedule(const QString& mapType, std::chrono::microseconds delay)
{
    Pause& pause = _pauses[mapType];
    if (pause.task != 0) {
        _scheduler->cancel(pause.task);
    }
    pause.task = _scheduler->schedule(this, delay, [this, mapType] { _releaseNext(mapType); });
}

void TileServerPauses::_releaseNext(const QString& mapType)
{
    {
        Pause& pause = _pauses[mapType];
        pause.task = 0;
        if (!pause.releasing) {
            pause.releasing = true;
            pause.turnsLeft = kReleaseTurns;
        }
    }

    if (_pauses[mapType].turnsLeft-- > 0) {
        // Before the request goes out: another one made while it does has to wait for its turn
        _schedule(mapType, kReleaseInterval);
        // Looked up anew each time: asking can hold further requests
        while (!_pauses[mapType].held.isEmpty()) {
            const Held next = _pauses[mapType].held.takeFirst();
            if (next.context && next.ask()) {
                return;
            }
        }
        _scheduler->cancel(_pauses[mapType].task);
    }

    // Nobody waits, or the server has answered enough requests
    Pause& pause = _pauses[mapType];
    pause.task = 0;
    pause.releasing = false;
    qCDebug(TileServerPausesLog) << "the server of" << mapType << "is asked for tiles as usual again";
    const QList<Held> held = std::exchange(pause.held, {});
    for (const Held& next : held) {
        if (next.context) {
            (void) next.ask();
        }
    }
}

std::optional<std::chrono::seconds> TileServerPauses::_retryAfter(const QNetworkReply* reply)
{
    const QHttpHeaders headers = reply->headers();
    if (!headers.contains(QHttpHeaders::WellKnownHeader::RetryAfter)) {
        return std::nullopt;
    }
    if (const std::optional<qint64> seconds = headers.intValue(QHttpHeaders::WellKnownHeader::RetryAfter)) {
        return std::chrono::seconds{std::max<qint64>(0, *seconds)};
    }
    const std::optional<QDateTime> date = headers.dateTimeValue(QHttpHeaders::WellKnownHeader::RetryAfter);
    if (date && date->isValid()) {
        return std::chrono::seconds{std::max<qint64>(0, QDateTime::currentDateTimeUtc().secsTo(*date))};
    }
    return std::nullopt;
}

bool TileServerPauses::hasNoTile(const QNetworkReply* reply)
{
    return (reply->error() == QNetworkReply::ContentNotFoundError) || (reply->error() == QNetworkReply::ContentGoneError);
}

bool TileServerPauses::failsForGood(const QNetworkReply* reply)
{
    constexpr int kHttpRequestTimeout = 408;
    constexpr int kHttpTooEarly = 425;
    const int status = tileReplyHttpStatus(reply);
    const bool clientError = (status >= 400) && (status < 500);
    return hasNoTile(reply) || (clientError && (status != kHttpRequestTimeout) && (status != kHttpTooEarly) && (status != kHttpTooManyRequests));
}
