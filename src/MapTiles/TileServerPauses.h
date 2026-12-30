#pragma once

#include <chrono>
#include <functional>
#include <optional>

#include <QtCore/QHash>
#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QString>

#include "RuntimeScheduler.h"

class QNetworkReply;

/// The map servers that answered that they were asked too often (HTTP 429), or that they are unavailable for a time
/// they named (HTTP 503 with Retry-After). All map types of a provider share its server, and so a pause.
/// Whatever fetches tiles tells of the replies it gets (replyFinished), and
/// asks before each request (hold), so that no part of QGroundControl goes on asking a server that wants quiet.
///
/// A pause is as long as the server's Retry-After, or kDefaultPause, within kMinPause and kMaxPause. One that follows
/// another without a good answer in between is at least twice as long. Once it ends, requests go out one by one,
/// kReleaseInterval apart. The server is asked as usual again when none waits for its turn, or after kReleaseTurns.
///
/// Main thread only.
class TileServerPauses : public QObject
{
    Q_OBJECT

public:
    static constexpr std::chrono::seconds kDefaultPause{30};
    static constexpr std::chrono::seconds kMinPause{1};
    static constexpr std::chrono::seconds kMaxPause{600};
    static constexpr std::chrono::milliseconds kReleaseInterval{250};
    static constexpr int kReleaseTurns = 40;

    static TileServerPauses* instance();

    /// \a scheduler times the pauses, and is not owned: a timer of the event loop if null
    explicit TileServerPauses(RuntimeScheduler* scheduler = nullptr, QObject* parent = nullptr);
    ~TileServerPauses() override;

    /// Holds a request for a tile of \a mapType while its server is paused, or requests held before are let through.
    /// \a ask is then called at its turn, unless \a context is gone. It returns whether it asked the server: a request
    /// that is no longer wanted takes no turn.
    /// \return false if the request can go now, and \a ask is not called
    bool hold(const QString& mapType, QObject* context, std::function<bool()> ask);

    /// True while the server of \a mapType wants no request. For requests that cannot wait.
    bool paused(const QString& mapType) const;

    /// Takes note of what the server of \a mapType answered.
    /// \return true if it asked to wait: the request is to be made again, through hold()
    bool replyFinished(const QString& mapType, const QNetworkReply* reply);

    /// The server has no such tile (HTTP 404 or 410)
    static bool hasNoTile(const QNetworkReply* reply);
    /// The same request would fail again: the server has no such tile, or refuses it, as for a missing token
    static bool failsForGood(const QNetworkReply* reply);

#ifdef QGC_UNITTEST_BUILD
    /// Replaces instance() until null is set
    static void setInstanceForTest(TileServerPauses* pauses);
#endif

private:
    struct Held
    {
        QPointer<QObject> context;
        std::function<bool()> ask;
    };

    struct Pause
    {
        RuntimeScheduler::TaskId task = 0;  ///< ends the pause, or the wait for the next turn; 0 if there is neither
        bool releasing = false;             ///< the pause is over, and requests take their turns
        int turnsLeft = 0;
        quint64 untilUs = 0;                ///< the time of the scheduler at which the pause ends
        std::chrono::seconds length{0};     ///< of the latest pause; 0 after a good answer
        QList<Held> held;                   ///< in the order they were held
    };

    /// The provider in the name of \a mapType, which is "<provider> <type>"
    static QString _serverOf(const QString& mapType);
    void _schedule(const QString& server, std::chrono::microseconds delay);
    void _releaseNext(const QString& server);
    static std::optional<std::chrono::seconds> _retryAfter(const QNetworkReply* reply);

    RuntimeScheduler* const _scheduler;
    QHash<QString, Pause> _pauses;  ///< by server (_serverOf)
};
