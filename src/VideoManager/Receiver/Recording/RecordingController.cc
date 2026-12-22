#include "RecordingController.h"

RecordingController::RecordingController(LogCategory log, std::chrono::milliseconds maxPartDuration)
    : _log(log)
    , _maxPartDuration(maxPartDuration)
{}

void RecordingController::start(const QString& file, VideoReceiver::FileFormat format)
{
    _plan.emplace(file, format, _maxPartDuration);
}

bool RecordingController::end()
{
    const bool recording = _plan.has_value();
    _plan.reset();
    return recording;
}

void RecordingController::onSessionEnded()
{
    if (_plan) {
        _plan->nextPart();
    }
}

bool RecordingController::continueWhenPartDue()
{
    if (!_plan || !_plan->partDue()) {
        return false;
    }
    _nextPart(*_plan);
    return true;
}

void RecordingController::onFileOpened(const QString& file)
{
    if (_plan) {
        (void) _plan->onFileOpened(file);
    }
}

void RecordingController::onFileClosed(const QString& file)
{
    if (_plan) {
        _plan->onFileClosed(file);
    }
}

bool RecordingController::onNeedsNewFile(const QString& file)
{
    if (!_plan || !recordsTo(file)) {
        return false;
    }
    _nextPart(*_plan);
    return true;
}

bool RecordingController::onNeedsFormat(const QString& file, VideoReceiver::FileFormat format)
{
    if (!_plan || !recordsTo(file)) {
        return false;
    }
    _plan->setFormat(format);
    qCDebug(_log) << "Recording to" << _plan->currentFile() << "instead of" << file;
    return true;
}

void RecordingController::_nextPart(RecordingPlan& plan)
{
    plan.nextPart();
    qCDebug(_log) << "Recording continues in" << plan.currentFile();
}
