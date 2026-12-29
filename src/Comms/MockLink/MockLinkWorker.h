#pragma once

#include <QtCore/QObject>

class MockLink;
class QTimer;

/// \brief Worker class that runs periodic tasks for MockLink simulation.
///
/// Operates on a separate thread to avoid blocking the main thread.
///
class MockLinkWorker : public QObject
{
    Q_OBJECT

public:
    explicit MockLinkWorker(MockLink* link, QObject* parent = nullptr);
    ~MockLinkWorker();

    /// Timer intervals in milliseconds
    static constexpr int kTimer1HzIntervalMs = 1000;     ///< 1 Hz tasks (battery, sys status, ADSB, etc.)
    static constexpr int kTimer10HzIntervalMs = 100;     ///< 10 Hz tasks (heartbeat, GPS, position)
    static constexpr int kTransferIntervalMs = 2;        ///< Between the batches of a running transfer (param list, standard modes, log download)
    static constexpr int kBootStatusTextDelayMs = 2000;  ///< Delay before sending the non-critical status text messages
    static constexpr int kStatusTextDelayMs = 10000;     ///< Delay before sending status text messages

public slots:
    void startWork();
    void stopWork();

    /// Sends batches until MockLink has no transfer left. Queue it after each request that starts one.
    void startTransfers();

private slots:
    void run1HzTasks();
    void run10HzTasks();
    void runTransferBatch();

    void sendStatusTextMessages();
    void sendBootStatusTextMessages();

private:
    MockLink* _mockLink = nullptr;
    QTimer* _timer1Hz = nullptr;
    QTimer* _timer10Hz = nullptr;
    QTimer* _transferTimer = nullptr;
    QTimer* _timerStatusText = nullptr;
    QTimer* _timerBootStatusText = nullptr;
};
