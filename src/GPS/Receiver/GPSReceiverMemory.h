#pragma once

#include <QtCore/QString>

#include "GPSReceiverConfig.h"
#include "GPSType.h"

/// What QGC remembers across restarts about the receiver on one connection: where detection last found it, and the
/// base it last set up.
class GPSReceiverMemory
{
public:
    /// A detected family and baud rate, and how often detection has failed there since.
    struct Detection
    {
        GPSReceiverHint hint;
        unsigned misses = 0;
    };

    /// @a source names the connection, such as a USB socket or a network address. Passive input is remembered apart.
    GPSReceiverMemory(const QString& source, bool passive);

    /// The settings key of the detection, which also identifies the connection and its role.
    [[nodiscard]] const QString& detectionKey() const { return _detectionKey; }

    /// The last detection, if it can serve a connection to @a type; else empty.
    [[nodiscard]] Detection detection(GPSType type) const;
    void saveDetection(GPSReceiverHint hint) const { _storeDetection({.hint = hint}); }
    /// Counts a failure to find @a previous again, and forgets it after the last one allowed.
    void detectionMissed(const Detection& previous) const { _storeDetection({.hint = previous.hint, .misses = previous.misses + 1}); }

    /// The base last set up, for a connection to @a type; accepts any receiver when none is saved.
    [[nodiscard]] GPSKnownReceiver base(GPSType type) const;
    void saveBase(const GPSKnownReceiver& base) const;

private:
    void _storeDetection(const Detection& detection) const;

    QString _detectionKey;
    QString _baseKey;
};
