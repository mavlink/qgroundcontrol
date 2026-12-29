#include "TuneStream.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

#include <QtCore/QtNumeric>

namespace {

constexpr double SQUARE_WAVE_AMPLITUDE = 0.2;  // square waves sound far louder than speech of the same peak level
constexpr double FADE_SECONDS = 0.003;         // avoids a click at each end of a note

}  // namespace

TuneStream::TuneStream(MMLTune tune, int sampleRate, int channelCount, QObject* parent)
    : QIODevice(parent)
    , _tune(std::move(tune))
    , _sampleRate(sampleRate)
    , _channelCount(channelCount)
{
    for (const MMLTune::Tone& tone : _tune.tones()) {
        _tuneSamples += _toneSamples(tone);
    }
    _remainingSamples = _tuneSamples;
}

qint64 TuneStream::_toneSamples(const MMLTune::Tone& tone) const
{
    return qRound64(tone.duration * _sampleRate);
}

qint64 TuneStream::bytesAvailable() const
{
    const qint64 samples = _tune.repeats() ? _tuneSamples : _remainingSamples;
    return (samples * _channelCount * static_cast<qint64>(sizeof(qint16))) + QIODevice::bytesAvailable();
}

bool TuneStream::atEnd() const
{
    return bytesAvailable() == 0;
}

qint16 TuneStream::_sample(const MMLTune::Tone& tone, qint64 toneSamples) const
{
    if (tone.frequency <= 0.0) {
        return 0;
    }
    const double cycles = static_cast<double>(_tonePosition) * tone.frequency / _sampleRate;
    const double level = ((cycles - std::floor(cycles)) < 0.5) ? 1.0 : -1.0;
    const auto edgeDistance = static_cast<double>(std::min(_tonePosition, toneSamples - 1 - _tonePosition));
    const double fade = std::min(edgeDistance / (FADE_SECONDS * _sampleRate), 1.0);
    return static_cast<qint16>(level * fade * tone.volume * SQUARE_WAVE_AMPLITUDE * std::numeric_limits<qint16>::max());
}

qint64 TuneStream::readData(char* data, qint64 maxSize)
{
    auto* out = reinterpret_cast<qint16*>(data);
    const qint64 frameSize = _channelCount * static_cast<qint64>(sizeof(qint16));
    const qint64 maxSamples = maxSize / frameSize;
    qint64 count = 0;
    while (count < maxSamples) {
        if (_remainingSamples == 0) {
            if (!_tune.repeats() || (_tuneSamples == 0)) {
                break;
            }
            _remainingSamples = _tuneSamples;
            _toneIndex = 0;
            _tonePosition = 0;
        }

        const MMLTune::Tone& tone = _tune.tones()[_toneIndex];
        const qint64 toneSamples = _toneSamples(tone);
        if (_tonePosition >= toneSamples) {
            _toneIndex++;
            _tonePosition = 0;
            continue;
        }
        out = std::fill_n(out, _channelCount, _sample(tone, toneSamples));
        count++;
        _tonePosition++;
        _remainingSamples--;
    }
    return count * frameSize;
}
