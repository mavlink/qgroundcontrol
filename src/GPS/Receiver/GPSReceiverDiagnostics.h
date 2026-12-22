#pragma once

#include <QtCore/QObject>
#include <QtCore/QStringList>
#include <QtQmlIntegration/QtQmlIntegration>

/// One receiver's connection history and current attempt. Negative durations are unavailable.
struct GPSReceiverDiagnostics
{
    Q_GADGET
    QML_VALUE_TYPE(gpsReceiverDiagnostics)

    // clang-format off
    Q_PROPERTY(int         attempts          MEMBER attempts          FINAL)
    Q_PROPERTY(int         interruptions     MEMBER interruptions     FINAL)
    Q_PROPERTY(QStringList failures          MEMBER failures          FINAL)
    Q_PROPERTY(int         retrySeconds      MEMBER retrySeconds      FINAL)
    Q_PROPERTY(qint64      detectionMs       MEMBER detectionMs       FINAL)
    Q_PROPERTY(qint64      configurationMs   MEMBER configurationMs   FINAL)
    Q_PROPERTY(qint64      uptimeSeconds     MEMBER uptimeSeconds     FINAL)
    Q_PROPERTY(qint64      messageAgeSeconds MEMBER messageAgeSeconds FINAL)
    // clang-format on

public:
    int attempts = 0;
    int interruptions = 0;
    QStringList failures;
    int retrySeconds = -1;
    qint64 detectionMs = -1;
    qint64 configurationMs = -1;
    qint64 uptimeSeconds = -1;
    qint64 messageAgeSeconds = -1;

    bool operator==(const GPSReceiverDiagnostics&) const = default;
};
