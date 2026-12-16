#pragma once

#include <chrono>
#include <optional>
#include <utility>
#include <vector>

#include <QtCore/QByteArray>
#include <QtCore/QElapsedTimer>
#include <QtCore/QObject>
#include <QtCore/QTimer>

#include "MMLTune.h"

class Fact;
class QAudioSink;
class TuneStream;

/// Plays the tunes vehicles send to this ground station, one at a time.
///
/// A new tune replaces the one playing. A repeating tune is remembered until the component which sent it sends
/// another tune or an empty one, so one vehicle's tune only interrupts another vehicle's alarm. The same tune again
/// from the same component, as from a vehicle on several links, carries on with the one already playing.
///
/// A vehicle sends a repeating tune again every few seconds while it plays it, so one which isn't sent again ends:
/// the stop was lost, or the vehicle went out of range or rebooted.
class TunePlayer : public QObject
{
    Q_OBJECT

public:
    /// The component a tune came from.
    struct Source
    {
        quint32 systemId = 0;
        quint8 componentId = 0;

        bool operator==(const Source&) const = default;
    };

    explicit TunePlayer(QObject* parent = nullptr);
    ~TunePlayer() override;

    static TunePlayer* instance();

    /// Nothing is heard until this is called.
    void init(Fact* volumeFact, Fact* mutedFact, Fact* enabledFact);

    /// Plays a tune. One with nothing to play stops the source's tune.
    void play(const Source& source, const QByteArray& tune);

    /// Stops everything a system asked for.
    void stopSystem(quint32 systemId);

    /// While disabled, tunes are ignored.
    void setEnabled(bool enabled);

protected:
    /// Starts the audio output. Returns false if the tune can't be played.
    virtual bool _startOutput(const MMLTune& tune);

    /// Silences the audio output at once.
    virtual void _stopOutput();

    /// Called once the audio output has played all of a tune.
    void _outputFinished();

    /// A repeating tune ends if it isn't sent again for this long. ArduPilot sends it every 2 seconds.
    std::chrono::milliseconds _repeatTimeout{5000};

private:
    /// A tune a component has sent.
    struct Request
    {
        Source source;
        QByteArray text;
        MMLTune tune;
        QElapsedTimer received;  ///< since the source last sent it
    };

    bool _isCopy(const Source& source, const QByteArray& tune) const;
    void _start(const Request& request);
    void _stopCurrent();
    void _resumeRepeating();
    void _outputStateChanged();
    void _releaseOutput();
    void _setVolume();
    void _expireRepeating();

    std::optional<Source> _current;
    std::vector<Request> _repeating;  ///< newest last

    /// The most recent tune, to recognise a copy of it from another link
    std::optional<Source> _lastSource;
    QByteArray _lastTune;
    QElapsedTimer _lastTuneTimer;

    /// Checks for repeating tunes which haven't been sent again
    QTimer _expiryTimer;

    bool _enabled = true;
    Fact* _volumeFact = nullptr;
    Fact* _mutedFact = nullptr;
    QAudioSink* _sink = nullptr;
    TuneStream* _stream = nullptr;
};
