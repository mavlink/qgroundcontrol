#pragma once

#include <chrono>
#include <optional>

#include <QtCore/QCoreApplication>
#include <QtCore/QHash>
#include <QtCore/QList>
#include <QtCore/QString>
#include <QtCore/QStringList>

#include "NTRIPConnectionConfig.h"

/// Chooses the caster a connection attempt goes to: the one entered in the settings or, with failover, a saved one.
/// The casters form a cycle, the entered one first and then the saved ones in their order. Times are on the caller's
/// monotonic clock.
class NTRIPCasterSelector
{
    Q_DECLARE_TR_FUNCTIONS(NTRIPCasterSelector)

public:
    struct SavedCaster
    {
        QString name;
        NTRIPConnectionConfig connection;
        bool operator==(const SavedCaster&) const = default;
    };

    /// Failures in a row before the next caster is tried.
    static constexpr int FAILOVER_ATTEMPTS = 3;

    /// Replaces the casters to choose from. The one in use stays, even if it is no longer among them.
    void setCasters(const NTRIPConnectionConfig& entered, const QList<SavedCaster>& saved, bool failover);

    /// The caster in use.
    const NTRIPConnectionConfig& connection() const { return _current ? _current->connection : _entered; }

    /// The saved caster in use; empty while the entered one is.
    const std::optional<SavedCaster>& savedCaster() const { return _current; }

    /// The saved caster in use was removed or edited, or failover was turned off.
    bool savedCasterWithdrawn() const { return _current && (!_failover || !_saved.contains(*_current)); }

    void useEntered();

    /// Admits the saved casters that were left out again.
    void clearRejections() { _rejected.clear(); }

    /// The caster in use delivered corrections.
    void recordSuccess() { _failures = 0; }

    /// Records a failure and moves on when it is time to. @a attempted is the connection that failed, which an edit
    /// of the settings may have replaced since. A failure that is not @a retryable leaves the saved caster in use out;
    /// that of the entered caster is the caller's to report. Returns whether another caster is now in use.
    bool recordFailure(const NTRIPConnectionConfig& attempted, bool retryable, std::chrono::milliseconds retryAfter, qint64 nowMs);

    /// How long the caster of @a connection still asked to be left alone, whichever account or mountpoint it is for.
    std::chrono::milliseconds retryDelay(const NTRIPConnectionConfig& connection, qint64 nowMs) const;
    void clearRetryDelays() { _retryUntilMs.clear(); }
    /// Drops the delays that are over and returns how long until the next one is.
    std::optional<std::chrono::milliseconds> expireRetryDelays(qint64 nowMs);

    /// Why each saved caster would be passed over now, in their order; empty for one that is ready.
    QStringList issues(qint64 nowMs) const;

private:
    /// Why the saved caster at @a index cannot be used, regardless of a delay it asked for.
    QString _issue(qsizetype index) const;
    bool _useNext(qint64 nowMs);

    NTRIPConnectionConfig _entered;
    QList<SavedCaster> _saved;
    bool _failover = false;
    std::optional<SavedCaster> _current;
    int _failures = 0;
    /// Saved casters that refused the connection, until they are edited or the rejections are cleared.
    QList<NTRIPConnectionConfig> _rejected;
    QHash<QString, qint64> _retryUntilMs;
};
