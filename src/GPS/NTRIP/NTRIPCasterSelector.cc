#include "NTRIPCasterSelector.h"

#include <algorithm>

#include <QtCore/QUrl>

#include "NTRIPError.h"

namespace {

bool sameStream(const NTRIPConnectionConfig& a, const NTRIPConnectionConfig& b)
{
    return a.url() == b.url() && a.username == b.username && a.password == b.password && a.allowSelfSignedCerts == b.allowSelfSignedCerts;
}

bool sameBackup(const NTRIPConnectionConfig& a, const NTRIPConnectionConfig& b)
{
    if (!sameStream(a, b)) {
        return false;
    }
    // A replacement certificate can resolve a TLS refusal. Equivalent host spellings can change the pin prefix.
    return !a.useTls || !a.allowSelfSignedCerts ||
        (a.validCertificatePin(a.pinnedCertificate) && b.validCertificatePin(b.pinnedCertificate) && a.pinnedCertificate.right(64) == b.pinnedCertificate.right(64));
}

/// All accounts and mountpoints on an endpoint share the caster's Retry-After.
QString retryKey(const NTRIPConnectionConfig& connection)
{
    return connection.url(false).toString();
}

}  // namespace

void NTRIPCasterSelector::setCasters(const NTRIPConnectionConfig& entered, const QList<SavedCaster>& saved, bool failover)
{
    _entered = entered;
    _saved = saved;
    _failover = failover;
    _rejected.removeIf([this](const NTRIPConnectionConfig& rejected) {
        return std::ranges::none_of(_saved, [&rejected](const SavedCaster& caster) { return sameBackup(rejected, caster.connection); });
    });
}

void NTRIPCasterSelector::useEntered()
{
    _current.reset();
    _failures = 0;
}

bool NTRIPCasterSelector::recordFailure(const NTRIPConnectionConfig& attempted, bool retryable, std::chrono::milliseconds retryAfter, qint64 nowMs)
{
    if (!retryable) {
        if (!_current) {
            return false;
        }
        _rejected.append(_current->connection);
        return _useNext(nowMs);
    }
    const bool busy = retryAfter.count() > 0;
    if (busy) {
        _retryUntilMs.insert(retryKey(attempted), nowMs + (std::min) (retryAfter, NTRIPFailure::MAX_RETRY_AFTER).count());
    }
    ++_failures;
    return _failover && (busy || _failures >= FAILOVER_ATTEMPTS) && _useNext(nowMs);
}

std::chrono::milliseconds NTRIPCasterSelector::retryDelay(const NTRIPConnectionConfig& connection, qint64 nowMs) const
{
    if (_retryUntilMs.isEmpty()) {
        return {};
    }
    return std::chrono::milliseconds{(std::max<qint64>) (0, _retryUntilMs.value(retryKey(connection)) - nowMs)};
}

std::optional<std::chrono::milliseconds> NTRIPCasterSelector::expireRetryDelays(qint64 nowMs)
{
    _retryUntilMs.removeIf([nowMs](auto it) { return it.value() <= nowMs; });
    if (_retryUntilMs.isEmpty()) {
        return std::nullopt;
    }
    return std::chrono::milliseconds{*std::min_element(_retryUntilMs.cbegin(), _retryUntilMs.cend()) - nowMs};
}

QStringList NTRIPCasterSelector::issues(qint64 nowMs) const
{
    QStringList issues;
    for (qsizetype index = 0; index < _saved.size(); ++index) {
        QString reason = _issue(index);
        if (reason.isEmpty() && retryDelay(_saved.at(index).connection, nowMs).count() > 0) {
            reason = tr("The caster asked QGC to wait before retrying.");
        }
        issues.append(reason);
    }
    return issues;
}

QString NTRIPCasterSelector::_issue(qsizetype index) const
{
    const auto& saved = _saved.at(index).connection;
    if (const QString error = saved.streamValidationError(); !error.isEmpty()) {
        return error;
    }
    const QUrl url = saved.url();
    if (!url.isValid() || url.host().isEmpty()) {
        return tr("Invalid caster address.");
    }
    if (saved.useTls && saved.allowSelfSignedCerts && !saved.validCertificatePin(saved.pinnedCertificate)) {
        return tr("Connect to this caster first and save it again after trusting its certificate.");
    }
    if (sameStream(saved, _entered)) {
        return tr("This profile matches the primary connection.");
    }
    if (std::ranges::any_of(_rejected, [&saved](const auto& rejected) { return sameBackup(saved, rejected); })) {
        return tr("This caster rejected the connection. Update its settings or reconnect to try again.");
    }
    for (qsizetype earlier = 0; earlier < index; ++earlier) {
        if (sameBackup(saved, _saved.at(earlier).connection)) {
            return tr("This profile duplicates an earlier backup.");
        }
    }
    return {};
}

bool NTRIPCasterSelector::_useNext(qint64 nowMs)
{
    // The entered caster is at -1. Walk one full cycle in priority order, including the current caster last.
    const qsizetype current = _current ? _saved.indexOf(*_current) : -1;
    qsizetype best = current;
    auto shortest = std::chrono::milliseconds::max();
    qsizetype next = current;
    do {
        next = next + 1 == _saved.size() ? -1 : next + 1;
        if (next >= 0 && !_issue(next).isEmpty()) {
            continue;
        }
        const auto delay = retryDelay(next < 0 ? _entered : _saved.at(next).connection, nowMs);
        if (delay < shortest) {
            best = next;
            shortest = delay;
            if (delay.count() == 0) {
                break;
            }
        }
    } while (next != current);

    const auto selected = best < 0 ? std::nullopt : std::optional(_saved.at(best));
    if (_current == selected) {
        return false;
    }
    _current = selected;
    _failures = 0;
    return true;
}
