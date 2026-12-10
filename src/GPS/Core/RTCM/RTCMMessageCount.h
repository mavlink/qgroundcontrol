#pragma once

#include <QtCore/QObject>

/// Frames received with one RTCM message ID; ID 0 counts unidentified frames.
struct RTCMMessageCount
{
    Q_GADGET

    // clang-format off
    Q_PROPERTY(int     messageId MEMBER messageId FINAL)
    Q_PROPERTY(quint64 count     MEMBER count     FINAL)
    // clang-format on

public:
    int messageId = 0;
    quint64 count = 0;

    bool operator==(const RTCMMessageCount&) const = default;
};
