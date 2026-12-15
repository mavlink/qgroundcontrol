#include "NTRIPSourceTableController.h"

#include <chrono>
#include <utility>

#include <QtCore/QPointer>

#include "MonotonicClock.h"
#include "NTRIPHttpSession.h"
#include "NTRIPSourceTable.h"
#include "QGCLoggingCategory.h"
#include "RuntimeScheduler.h"
#include "ScheduledTask.h"

QGC_LOGGING_CATEGORY(NTRIPSourceTableControllerLog, "GPS.NTRIPSourceTableController")

struct NTRIPSourceTableController::FetchAttempt
{
    FetchAttempt(RuntimeScheduler* scheduler, QObject* context)
        : timeout(scheduler, context)
    {}

    QPointer<NTRIPHttpSession> session;
    ScheduledTask timeout;
    QByteArray body;
};

NTRIPSourceTableController::NTRIPSourceTableController(QObject* parent, RuntimeScheduler* scheduler, std::shared_ptr<NTRIPCasterVersions> casterVersions)
    : QObject(parent)
    , _model(new NTRIPSourceTableModel(this))
    , _sortedModel(new NTRIPSourceTableSortModel(_model, this))
    , _scheduler(RuntimeScheduler::orDefault(scheduler, this))
    , _casterVersions(std::move(casterVersions))
{
    connect(_model, &NTRIPSourceTableModel::countChanged, this, &NTRIPSourceTableController::mountpointCountChanged);
}

NTRIPSourceTableController::~NTRIPSourceTableController()
{
    // Detach the session before child cleanup so its callbacks cannot reach a destroyed controller.
    _abortFetch();
}

QAbstractItemModel* NTRIPSourceTableController::mountpointModel() const
{
    return _sortedModel;
}

int NTRIPSourceTableController::mountpointCount() const
{
    return _model->count();
}

QString NTRIPSourceTableController::mountpointFilter() const
{
    return _sortedModel->nameFilter();
}

void NTRIPSourceTableController::setMountpointFilter(const QString& filter)
{
    if (filter != _sortedModel->nameFilter()) {
        _sortedModel->setNameFilter(filter);
        emit mountpointFilterChanged();
    }
}

void NTRIPSourceTableController::fetch(const NTRIPConnectionConfig& config, const QGeoCoordinate& sortCoord)
{
    auto casterConfig = config;
    casterConfig.mountpoint.clear();
    const bool sameCaster = casterConfig == _lastFetchConfig;
    const QString error = casterConfig.validationError();

    if (error.isEmpty() && _attempt && sameCaster) {
        _sortCoord = sortCoord;
        return;
    }

    _abortFetch();
    if (!error.isEmpty()) {
        _onFetchError(error);
        return;
    }

    if (_model->count() > 0 && _cacheStoredAtUs && sameCaster) {
        const auto nowUs = _scheduler->nowUs();
        if (MonotonicClock::fresh(*_cacheStoredAtUs, nowUs, CACHE_TTL)) {
            qCDebug(NTRIPSourceTableControllerLog) << "Source table cache hit, age:"
                                                   << std::chrono::duration_cast<std::chrono::milliseconds>(*MonotonicClock::age(*_cacheStoredAtUs, nowUs));
            _sortCoord = sortCoord;
            const auto generation = _fetchGeneration;
            _model->updateDistances(_sortCoord);
            if (generation == _fetchGeneration) {
                _setFetchState(FetchStatus::Success, QString());
            }
            return;
        }
    }

    _cacheStoredAtUs.reset();
    _sortCoord = sortCoord;
    const QString previousWarning = securityWarning();
    _lastFetchConfig = casterConfig;

    if (casterConfig.sendsCredentialsInClear()) {
        qCWarning(NTRIPSourceTableControllerLog) << "Sending source-table credentials without TLS";
    }
    _startFetch();
    if (securityWarning() != previousWarning) {
        emit securityWarningChanged();
    }
    // The session reports failures to open asynchronously or, without a TLS backend, already from _startFetch().
    if (_attempt) {
        _setFetchState(FetchStatus::InProgress, QString());
    }
}

void NTRIPSourceTableController::_startFetch()
{
    _attempt = std::make_unique<FetchAttempt>(_scheduler, this);
    auto* session = new NTRIPHttpSession(this, _scheduler, NTRIPHttpPurpose::SourceTable);
    _attempt->session = session;
    // _abortFetch() retires the session, which disconnects it, so these run only for the live attempt.
    connect(session, &NTRIPHttpSession::certificatePinned, this, [this](const QString& pin) {
        _lastFetchConfig.pinnedCertificate = pin;
        emit certificatePinned(pin);
    });
    connect(session, &NTRIPHttpSession::responseStarted, this, &NTRIPSourceTableController::_armFetchTimeout);
    connect(session, &NTRIPHttpSession::bodyReceived, this, &NTRIPSourceTableController::_readReply);
    connect(session, &NTRIPHttpSession::failed, this, [this](const NTRIPFailure& failure) { _finishFetch(failure.detail); });
    // Some casters omit the terminator. Only a cleanly framed response can finish that way.
    connect(session, &NTRIPHttpSession::finished, this, [this]() { _finishFetch({}, ntripSourceTableComplete(_attempt->body, 0, true)); });
    _armFetchTimeout();
    if (const QString openError = session->open(_lastFetchConfig, _casterVersions); !openError.isEmpty()) {
        _finishFetch(openError);
    }
}

void NTRIPSourceTableController::_armFetchTimeout()
{
    // An inactivity timeout: a large table on a slow link keeps the fetch alive while bytes arrive.
    _attempt->timeout.schedule(FETCH_TIMEOUT, [this]() {
        // A refusal the caster is still explaining ends on its own deadline.
        if (_attempt->session && _attempt->session->awaitingErrorBody()) {
            return;
        }
        // A caster that sent the terminator without a line ending, and since then neither more nor a close, has
        // ended its table there.
        const bool terminated = ntripSourceTableComplete(_attempt->body, 0, true);
        _finishFetch(terminated ? QString() : tr("Source table request timed out"));
    });
}

void NTRIPSourceTableController::_readReply(const QByteArray& bytes)
{
    _armFetchTimeout();
    if (bytes.size() > MAX_SOURCE_TABLE_BYTES - _attempt->body.size()) {
        _finishFetch(tr("Source table too large (exceeds %1 MB)").arg(MAX_SOURCE_TABLE_BYTES / (1024 * 1024)));
        return;
    }
    const qsizetype checkedSize = _attempt->body.size();
    _attempt->body += bytes;
    // A complete table ends the fetch before any framing error in the bytes that follow it.
    if (ntripSourceTableComplete(_attempt->body, checkedSize)) {
        _finishFetch();
    }
}

void NTRIPSourceTableController::_finishFetch(const QString& error, bool terminated)
{
    if (!_attempt) {
        return;
    }
    const QByteArray body = _attempt->body;
    _abortFetch();
    if (error.isEmpty()) {
        _onSourceTableReceived(QString::fromUtf8(body), terminated);
    } else {
        _onFetchError(error);
    }
}

void NTRIPSourceTableController::_onSourceTableReceived(const QString& table, bool terminated)
{
    // Model notifications can synchronously clear the caster or start another fetch.
    const auto generation = _fetchGeneration;
    _model->parseSourceTable(table, _sortCoord);
    if (generation != _fetchGeneration) {
        return;
    }
    if (_model->count() == 0) {
        // An empty list alone would look as if nothing had been fetched. Without the terminator, only a mountpoint
        // tells a table from what any other server answers.
        _onFetchError(terminated ? tr("The caster's source table lists no mountpoints") : tr("Response does not contain a valid source table"));
        return;
    }
    _cacheStoredAtUs = _scheduler->nowUs();
    _setFetchState(FetchStatus::Success, QString());
}

void NTRIPSourceTableController::_onFetchError(const QString& error)
{
    _cacheStoredAtUs.reset();
    const auto generation = _fetchGeneration;
    _model->clear();
    if (generation == _fetchGeneration) {
        _setFetchState(FetchStatus::Error, error);
    }
}

void NTRIPSourceTableController::_setFetchState(FetchStatus status, const QString& error)
{
    const bool statusChanged = std::exchange(_fetchStatus, status) != status;
    const bool errorChanged = std::exchange(_fetchError, error) != error;
    if (errorChanged) {
        emit fetchErrorChanged();
    }
    if (statusChanged) {
        emit fetchStatusChanged();
    }
}

void NTRIPSourceTableController::_abortFetch()
{
    ++_fetchGeneration;
    if (!_attempt) {
        return;
    }
    // retire() disconnects the session before aborting it, so the abort cannot call back into this controller.
    if (_attempt->session) {
        _attempt->session->retire();
    }
    _attempt.reset();
}

void NTRIPSourceTableController::clearIfCasterChanged(NTRIPConnectionConfig caster)
{
    caster.mountpoint.clear();
    if (_fetchStatus == FetchStatus::Idle || caster == _lastFetchConfig) {
        return;
    }
    _abortFetch();
    _cacheStoredAtUs.reset();
    const bool hadWarning = !securityWarning().isEmpty();
    _lastFetchConfig = {};
    const auto generation = _fetchGeneration;
    _model->clear();
    if (generation == _fetchGeneration) {
        setMountpointFilter({});
    }
    if (generation == _fetchGeneration) {
        _setFetchState(FetchStatus::Idle, {});
    }
    if (hadWarning) {
        emit securityWarningChanged();
    }
}

void NTRIPSourceTableController::cancel()
{
    _abortFetch();
    if (_fetchStatus == FetchStatus::InProgress) {
        _setFetchState(FetchStatus::Idle, QString());
    }
}
