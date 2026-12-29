#pragma once

#include <QtCore/QIODevice>

#include "MMLTune.h"

/// Synthesises a tune as 16-bit PCM, the same in every channel, while it is read, so playback starts at once however long the tune is.
/// Repeating tunes never end.
class TuneStream : public QIODevice
{
    Q_OBJECT

public:
    TuneStream(MMLTune tune, int sampleRate, int channelCount, QObject* parent = nullptr);

    bool isSequential() const override { return true; }

    qint64 bytesAvailable() const override;
    bool atEnd() const override;

protected:
    qint64 readData(char* data, qint64 maxSize) override;

    qint64 writeData(const char*, qint64) override { return -1; }

private:
    /// Samples (per channel) in a tone.
    qint64 _toneSamples(const MMLTune::Tone& tone) const;

    qint16 _sample(const MMLTune::Tone& tone, qint64 toneSamples) const;

    const MMLTune _tune;
    const int _sampleRate;
    const int _channelCount;
    qint64 _tuneSamples = 0;       ///< samples in one play-through
    qint64 _remainingSamples = 0;  ///< samples left in this play-through
    size_t _toneIndex = 0;
    qint64 _tonePosition = 0;
};
