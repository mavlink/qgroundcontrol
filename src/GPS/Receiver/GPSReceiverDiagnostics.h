#pragma once

#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QStringList>
#include <QtQmlIntegration/qqmlintegration.h>

#include "GPSType.h"

namespace GPSReceiverMessages {

struct Failure;

}

/// One receiver's connection history and current attempt. Negative durations are unavailable.
struct GPSReceiverDiagnostics
{
    Q_GADGET
    QML_VALUE_TYPE(gpsReceiverDiagnostics)

    // clang-format off
    Q_PROPERTY(int         attempts           MEMBER attempts           FINAL)
    Q_PROPERTY(int         interruptions      MEMBER interruptions      FINAL)
    Q_PROPERTY(QStringList failures           MEMBER failures           FINAL)
    Q_PROPERTY(int         retrySeconds       MEMBER retrySeconds       FINAL)
    Q_PROPERTY(qint64      detectionMs        MEMBER detectionMs        FINAL)
    Q_PROPERTY(qint64      configurationMs    MEMBER configurationMs    FINAL)
    Q_PROPERTY(qint64      uptimeSeconds      MEMBER uptimeSeconds      FINAL)
    Q_PROPERTY(qint64      messageAgeSeconds  MEMBER messageAgeSeconds  FINAL)
    Q_PROPERTY(qint64      correctionsAccepted MEMBER correctionsAccepted FINAL)
    Q_PROPERTY(qint64      correctionsDropped  MEMBER correctionsDropped  FINAL)
    Q_PROPERTY(qint64      correctionsExpired  MEMBER correctionsExpired  FINAL)
    Q_PROPERTY(qint64      firstFixMs         MEMBER firstFixMs         FINAL)
    Q_PROPERTY(qint64      connectedSeconds   MEMBER connectedSeconds   FINAL)
    Q_PROPERTY(int         availabilityTenths MEMBER availabilityTenths FINAL)
    Q_PROPERTY(QString     lastDisconnect     MEMBER lastDisconnect     FINAL)
    Q_PROPERTY(qint64      recoveryMs         MEMBER recoveryMs         FINAL)
    Q_PROPERTY(qint64      outageSeconds      MEMBER outageSeconds      FINAL)
    Q_PROPERTY(bool        unstable           MEMBER unstable           FINAL)
    Q_PROPERTY(QString     guidance           MEMBER guidance           FINAL)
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
    qint64 correctionsAccepted = -1;
    qint64 correctionsDropped = -1;
    qint64 correctionsExpired = -1;
    qint64 firstFixMs = -1;
    qint64 connectedSeconds = 0;
    int availabilityTenths = -1;
    QString lastDisconnect;
    qint64 recoveryMs = -1;
    qint64 outageSeconds = -1;
    bool unstable = false;
    QString guidance;

    bool operator==(const GPSReceiverDiagnostics&) const = default;
};

/// Monotonic durations across attempts at one endpoint. An operator pause stops the availability clock.
class GPSReceiverHistory
{
public:
    void start(qint64 now, GPSType type);
    void detected(GPSType type) { _type = type; }
    void ready(qint64 now);
    void failed(qint64 now, const GPSReceiverMessages::Failure& failure, const QString& detail, const GPSReceiverDiagnostics& timings);
    void pause(qint64 now);
    GPSReceiverDiagnostics snapshot(qint64 now) const;
    QString report(const GPSReceiverDiagnostics& diagnostics, bool positionOnly) const;

private:
    struct Failure
    {
        qint64 when;
        QString label;
        QString description;
    };

    void _endUptime(qint64 now);

    GPSType _type = GPSType::automatic;
    GPSReceiverDiagnostics _stats;
    QList<Failure> _recent;
    qint64 _startMs = -1;
    qint64 _readyMs = -1;
    qint64 _lostMs = -1;
    qint64 _elapsedMs = 0;
    qint64 _connectedMs = 0;
};
