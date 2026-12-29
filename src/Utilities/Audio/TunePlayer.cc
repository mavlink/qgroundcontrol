#include "TunePlayer.h"

#include <algorithm>
#include <chrono>

#include <QtCore/QApplicationStatic>
#include <QtMultimedia/QAudioDevice>
#include <QtMultimedia/QAudioFormat>
#include <QtMultimedia/QAudioSink>
#include <QtMultimedia/QMediaDevices>

#include "Fact.h"
#include "QGCLoggingCategory.h"
#include "TuneStream.h"

QGC_LOGGING_CATEGORY(TunePlayerLog, "Utilities.TunePlayer");

Q_APPLICATION_STATIC(TunePlayer, _tunePlayer);

namespace {

// Long enough to ride out a busy main thread, which is what fills the buffer
constexpr std::chrono::microseconds TUNE_BUFFER_DURATION = std::chrono::milliseconds(250);

constexpr double MIN_TUNE_SECONDS = 0.001;

// A copy of a tune which arrives within this long of the first is the same one, sent on another link
constexpr qint64 DUPLICATE_TUNE_MS = 500;

// How often to check for repeating tunes which haven't been sent again
constexpr std::chrono::milliseconds REPEAT_CHECK_INTERVAL{100};

}  // namespace

TunePlayer::TunePlayer(QObject* parent)
    : QObject(parent)
{
    _expiryTimer.setInterval(REPEAT_CHECK_INTERVAL);
    (void) connect(&_expiryTimer, &QTimer::timeout, this, &TunePlayer::_expireRepeating);
}

TunePlayer::~TunePlayer() = default;

TunePlayer* TunePlayer::instance()
{
    return _tunePlayer();
}

void TunePlayer::init(Fact* volumeFact, Fact* mutedFact, Fact* enabledFact)
{
    if (_volumeFact || !volumeFact || !mutedFact || !enabledFact) {
        return;
    }

    _volumeFact = volumeFact;
    _mutedFact = mutedFact;
    (void) connect(_volumeFact, &Fact::rawValueChanged, this, &TunePlayer::_setVolume);
    (void) connect(_mutedFact, &Fact::rawValueChanged, this, &TunePlayer::_setVolume);
    (void) connect(enabledFact, &Fact::rawValueChanged, this, [this](const QVariant& value) { setEnabled(value.toBool()); });
    setEnabled(enabledFact->rawValue().toBool());
}

void TunePlayer::play(const Source& source, const QByteArray& tune)
{
    qCDebug(TunePlayerLog) << "system:" << source.systemId << "component:" << source.componentId << "tune:" << tune;

    if (!_enabled) {
        return;
    }
    // The alarm the source is sounding, sent again or from another link
    const auto alarm = std::ranges::find_if(_repeating, [&](const Request& request) { return (request.source == source) && (request.text == tune); });
    if (alarm != _repeating.end()) {
        alarm->received.start();
        return;
    }
    if (_isCopy(source, tune)) {
        return;
    }
    _lastSource = source;
    _lastTune = tune;
    _lastTuneTimer.start();

    std::erase_if(_repeating, [&source](const Request& request) { return request.source == source; });

    Request request{.source = source, .text = tune, .tune = MMLTune::parse(std::string_view(tune.constData(), static_cast<size_t>(tune.size()))), .received = {}};
    if (request.tune.duration() < MIN_TUNE_SECONDS) {
        if (_current == source) {
            _stopCurrent();
        }
        return;
    }

    if (request.tune.repeats()) {
        request.received.start();
        _repeating.push_back(request);
        _expiryTimer.start();
    }
    _start(request);
}

bool TunePlayer::_isCopy(const Source& source, const QByteArray& tune) const
{
    return (_lastSource == source) && (_lastTune == tune) && (_lastTuneTimer.elapsed() < DUPLICATE_TUNE_MS);
}

void TunePlayer::_expireRepeating()
{
    bool currentExpired = false;
    std::erase_if(_repeating, [this, &currentExpired](const Request& request) {
        if (request.received.elapsed() < _repeatTimeout.count()) {
            return false;
        }
        qCDebug(TunePlayerLog) << "system:" << request.source.systemId << "component:" << request.source.componentId << "stopped sending its tune";
        currentExpired = currentExpired || (_current == request.source);
        return true;
    });
    if (_repeating.empty()) {
        _expiryTimer.stop();
    }
    if (currentExpired) {
        _stopCurrent();
    }
}

void TunePlayer::stopSystem(quint32 systemId)
{
    std::erase_if(_repeating, [systemId](const Request& request) { return request.source.systemId == systemId; });
    if (_current && (_current->systemId == systemId)) {
        _stopCurrent();
    }
}

void TunePlayer::setEnabled(bool enabled)
{
    _enabled = enabled;
    if (!_enabled) {
        _repeating.clear();
        if (_current) {
            _stopCurrent();
        }
    }
}

void TunePlayer::_start(const Request& request)
{
    if (_current) {
        _stopOutput();
    }
    if (_startOutput(request.tune)) {
        _current = request.source;
    } else {
        // The output isn't usable, so don't keep trying
        _current.reset();
        _repeating.clear();
    }
}

void TunePlayer::_stopCurrent()
{
    _stopOutput();
    _current.reset();
    _resumeRepeating();
}

void TunePlayer::_outputFinished()
{
    _current.reset();
    _resumeRepeating();
}

void TunePlayer::_resumeRepeating()
{
    if (!_repeating.empty()) {
        // _start() can change _repeating
        const Request request = _repeating.back();
        _start(request);
    }
}

bool TunePlayer::_startOutput(const MMLTune& tune)
{
    if (!_volumeFact) {
        return false;
    }

    const QAudioDevice device = QMediaDevices::defaultAudioOutput();
    if (device.isNull()) {
        qCWarning(TunePlayerLog) << "No audio output device";
        return false;
    }

    QAudioFormat format;
    format.setSampleRate(device.preferredFormat().sampleRate());
    // Qt can play mono through the left speaker only
    format.setChannelCount(std::clamp(device.preferredFormat().channelCount(), 1, 2));
    format.setSampleFormat(QAudioFormat::Int16);
    if (!device.isFormatSupported(format)) {
        qCWarning(TunePlayerLog) << "Unsupported audio format:" << format << "device:" << device.description();
        return false;
    }

    _sink = new QAudioSink(device, format, this);
    _sink->setBufferSize(format.bytesForDuration(TUNE_BUFFER_DURATION.count()));
    _setVolume();
    _stream = new TuneStream(tune, format.sampleRate(), format.channelCount(), _sink);
    (void) _stream->open(QIODevice::ReadOnly | QIODevice::Unbuffered);
    _sink->start(_stream);
    if (_sink->error() != QtAudio::NoError) {
        qCWarning(TunePlayerLog) << "Failed to start audio output:" << _sink->error();
        _releaseOutput();
        return false;
    }

    (void) connect(_sink, &QAudioSink::stateChanged, this, &TunePlayer::_outputStateChanged);
    return true;
}

void TunePlayer::_stopOutput()
{
    if (_sink) {
        (void) _sink->disconnect(this);
        _sink->reset();
        _releaseOutput();
    }
}

void TunePlayer::_outputStateChanged()
{
    if ((_sink->state() == QtAudio::IdleState) && _stream->atEnd()) {
        (void) _sink->disconnect(this);
        _sink->stop();
        _releaseOutput();
        _outputFinished();
    } else if (_sink->state() == QtAudio::StoppedState) {
        qCWarning(TunePlayerLog) << "Audio output stopped:" << _sink->error();
        (void) _sink->disconnect(this);
        _releaseOutput();
        _current.reset();
        _repeating.clear();
    }
}

void TunePlayer::_releaseOutput()
{
    // This can be called from the sink's own signal
    _sink->deleteLater();
    _sink = nullptr;
    _stream = nullptr;
}

void TunePlayer::_setVolume()
{
    if (_sink) {
        const double percent = _mutedFact->rawValue().toBool() ? 0.0 : _volumeFact->rawValue().toDouble();
        _sink->setVolume(std::clamp(percent / 100.0, 0.0, 1.0));
    }
}
