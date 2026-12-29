#pragma once

#include <atomic>

#include <QtCore/QByteArray>
#include <QtCore/QMetaObject>

/// Bytes waiting for a link worker's event loop. The device queue cannot account for them yet.
class PostedWrites
{
public:
    /// Owned by @a worker. Keep each write counted until the worker has updated its device backlog.
    template <typename Worker>
    void post(Worker* worker, const QByteArray& data)
    {
        _bytes += data.size();
        const bool queued = QMetaObject::invokeMethod(
            worker,
            [this, worker, data]() {
                worker->writeData(data);
                _bytes -= data.size();
            },
            Qt::QueuedConnection);
        if (!queued) {
            _bytes -= data.size();
        }
    }

    qint64 bytes() const { return _bytes; }

private:
    std::atomic<qint64> _bytes{0};
};
