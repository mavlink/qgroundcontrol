#pragma once

#include <memory>
#include <utility>

#include <QtCore/QByteArray>
#include <QtCore/QCoreApplication>
#include <QtCore/QEvent>
#include <QtCore/QList>
#include <QtCore/QPointer>
#include <QtCore/QString>

#include "GPSReceiver.h"
#include "GPSReceiverWorker.h"
#include "Support/GPSTestHelpers.h"

namespace GPSTest {

class ScriptedReceiverWorker : public GPSReceiverWorker
{
    Q_OBJECT

public:
    ScriptedReceiverWorker(GPSReceiverWorker::TransportFactory transportFactory, GPSType type, const GPSReceiverConfig& config, QObject* parent = nullptr)
        : GPSReceiverWorker(std::move(transportFactory), type, config, parent)
        , _type(type)
        , _capturedConfig(config)
    {}

    void start() override {}

    void stop() override { _stopped = true; }

    GPSType type() const { return _type; }

    const GPSReceiverConfig& capturedConfig() const { return _capturedConfig; }

    bool stopped() const { return _stopped; }

    /// Advance the last decoded receipt without publishing a position or restarting the worker.
    using GPSReceiverWorker::recordDecodedMessage;

    void finishCorrection(qsizetype bytes, bool accepted, qint64 nowMs) { recordCorrectionResult(bytes, accepted ? CorrectionResult::Accepted : CorrectionResult::Dropped, nowMs); }

    void opened()
    {
        emit transportOpened();
        deliverQueuedCalls();
    }

    void detected(GPSType type)
    {
        emit receiverDetected(type);
        deliverQueuedCalls();
    }

    void ready(const QString& identity = {}, unsigned baud = 0)
    {
        reportReady(identity, baud);
        deliverQueuedCalls();
    }

    void data(const QByteArray& bytes)
    {
        emit dataReceived(bytes);
        deliverQueuedCalls();
    }

    void position(const GPSPositionReport& report)
    {
        emit positionUpdated(report);
        deliverQueuedCalls();
    }

    void satellites(const GPSSatelliteReport& report)
    {
        emit satelliteInfoUpdated(report);
        deliverQueuedCalls();
    }

    void survey(const GPSSurveyReport& report)
    {
        emit surveyInStatusUpdated(report);
        deliverQueuedCalls();
    }

    void rtcm(const QByteArray& bytes, qint64 receivedAtMs = 0)
    {
        emit rtcmDataReceived(bytes, receivedAtMs);
        deliverQueuedCalls();
    }

    void input(GPSInputProblem problem)
    {
        emit inputProblem(problem);
        deliverQueuedCalls();
    }

    void positionSetup(const QString& error)
    {
        emit positionSetupFinished(error);
        deliverQueuedCalls();
    }

    void fail(GPSConnectionError error, const QString& detail = {})
    {
        emit connectionError(error, detail);
        deliverQueuedCalls();
    }

    void finish()
    {
        emit finished();
        deliverQueuedCalls();
    }

private:
    GPSType _type;
    GPSReceiverConfig _capturedConfig;
    bool _stopped = false;
};

class ScriptedReceiverWorkerFactory
{
public:
    GPSReceiver::WorkerFactory workerFactory()
    {
        return [workers = _workers](GPSReceiverWorker::TransportFactory transportFactory, GPSType type, const GPSReceiverConfig& config, QObject* parent) {
            auto* worker = new ScriptedReceiverWorker(std::move(transportFactory), type, config, parent);
            workers->created.append(worker);
            return worker;
        };
    }

    qsizetype count() const { return _workers->created.size(); }

    ScriptedReceiverWorker* current() const { return _workers->created.isEmpty() ? nullptr : _workers->created.last().data(); }

    /// Completes the cancellation of retired workers, which hold their serial port until then.
    void finishRetired() const
    {
        for (const QPointer<ScriptedReceiverWorker>& retired : std::as_const(_workers->created)) {
            if (retired && retired->stopped()) {
                retired->finish();
            }
        }
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    }

private:
    // A retired worker has no parent and no real thread to signal finished(). Keep it available for late
    // callbacks until both the factory and the receiver holding its callable have gone away.
    struct Workers
    {
        ~Workers()
        {
            for (const auto& worker : std::as_const(created)) {
                if (worker && !worker->parent()) {
                    delete worker.data();
                }
            }
        }

        QList<QPointer<ScriptedReceiverWorker>> created;
    };
    const std::shared_ptr<Workers> _workers = std::make_shared<Workers>();
};

}  // namespace GPSTest
