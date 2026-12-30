#pragma once

#include <cstdint>

#include <QtCore/QString>

#include "MAVLinkMessageType.h"

class SigningController;

/// \brief What a SigningController needs of the stored signing keys.
class SigningKeyStore
{
public:
    virtual ~SigningKeyStore() = default;

    /// Last persisted signing timestamp for `name`, or 0 if unknown / no entry.
    virtual uint64_t lastTimestamp(const QString& name) const = 0;

    /// Update in-memory + persisted last-timestamp for `name`. Monotonic — older values are dropped.
    virtual void recordTimestamp(const QString& name, uint64_t ts) = 0;

    /// Try every stored key against `message`'s signature; on match, configures `controller` and returns the key name.
    virtual QString tryDetectKey(SigningController* controller, const mavlink_message_t& message) = 0;
};
