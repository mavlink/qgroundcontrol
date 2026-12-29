#include "MockLinkWorker.h"

#include <QtCore/QTimer>

#include "MockLink.h"

MockLinkWorker::MockLinkWorker(MockLink* link, QObject* parent)
    : QObject(parent)
    , _mockLink(link)
{}

MockLinkWorker::~MockLinkWorker()
{
    stopWork();
}

void MockLinkWorker::startWork()
{
    // Prevent double-start which would leak timers
    if (_timer1Hz) {
        return;
    }

    _timer1Hz = new QTimer(this);
    _timer10Hz = new QTimer(this);
    _transferTimer = new QTimer(this);
    _timerStatusText = new QTimer(this);
    _timerBootStatusText = new QTimer(this);

    (void) connect(_timer1Hz, &QTimer::timeout, this, &MockLinkWorker::run1HzTasks);
    (void) connect(_timer10Hz, &QTimer::timeout, this, &MockLinkWorker::run10HzTasks);
    (void) connect(_transferTimer, &QTimer::timeout, this, &MockLinkWorker::runTransferBatch);
    (void) connect(_timerStatusText, &QTimer::timeout, this, &MockLinkWorker::sendStatusTextMessages);
    (void) connect(_timerBootStatusText, &QTimer::timeout, this, &MockLinkWorker::sendBootStatusTextMessages);

    _timer1Hz->start(kTimer1HzIntervalMs);
    _timer10Hz->start(kTimer10HzIntervalMs);

    if (_mockLink && _mockLink->shouldSendStatusText()) {
        _timerBootStatusText->setSingleShot(true);
        _timerBootStatusText->start(kBootStatusTextDelayMs);
        _timerStatusText->setSingleShot(true);
        _timerStatusText->start(kStatusTextDelayMs);
    }

    run1HzTasks();
    run10HzTasks();
}

void MockLinkWorker::stopWork()
{
    if (_timer1Hz) {
        _timer1Hz->stop();
    }
    if (_timer10Hz) {
        _timer10Hz->stop();
    }
    // Gone rather than stopped, so that a later request can't start it again
    delete _transferTimer;
    _transferTimer = nullptr;
    if (_timerStatusText) {
        _timerStatusText->stop();
    }
    if (_timerBootStatusText) {
        _timerBootStatusText->stop();
    }
}

void MockLinkWorker::run1HzTasks()
{
    if (_mockLink) {
        _mockLink->run1HzTasks();
    }
}

void MockLinkWorker::run10HzTasks()
{
    if (_mockLink) {
        _mockLink->run10HzTasks();
    }
}

void MockLinkWorker::startTransfers()
{
    if (_transferTimer && !_transferTimer->isActive()) {
        _transferTimer->start(kTransferIntervalMs);
    }
}

void MockLinkWorker::runTransferBatch()
{
    // A request that arrives after this check has queued another startTransfers()
    if (!_mockLink || !_mockLink->runTransferBatch()) {
        _transferTimer->stop();
    }
}

void MockLinkWorker::sendStatusTextMessages()
{
    if (_mockLink) {
        _mockLink->sendStatusTextMessages();
    }
}

void MockLinkWorker::sendBootStatusTextMessages()
{
    if (_mockLink) {
        _mockLink->sendBootStatusTextMessages();
    }
}
