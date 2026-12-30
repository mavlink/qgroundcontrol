#include "QGCLoggingCategory.h"
#include "QGCStateMachine.h"
#include "RuntimeScheduler.h"

QGC_LOGGING_CATEGORY(QGCStateMachineLog, "Utilities.StateMachine.QGCStateMachine")

QGCState::QGCState(const QString& stateName, QState* parentState)
    : QState(QState::ExclusiveStates, parentState)
{
    setObjectName(stateName);
}

QGCStateMachine* QGCState::machine() const
{
    return qgcStateMachineOf(this);
}

QString QGCState::stateName() const
{
    return qualifiedStateName(this);
}

RuntimeScheduler* QGCState::scheduler()
{
    if (const QGCStateMachine* const stateMachine = machine()) {
        return stateMachine->scheduler();
    }

    _ownScheduler = RuntimeScheduler::orDefault(_ownScheduler, this);
    return _ownScheduler;
}

void QGCState::onEntry(QEvent* event)
{
    QState::onEntry(event);
    qCDebug(QGCStateMachineLog) << "Entered" << stateName();
}

void QGCState::onExit(QEvent* event)
{
    if (_exitCallback) {
        _exitCallback();
    }

    QState::onExit(event);
    qCDebug(QGCStateMachineLog) << "Exited" << stateName();
}
