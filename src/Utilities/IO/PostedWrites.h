#pragma once

#include <atomic>
#include <utility>

#include <QtCore/QByteArray>
#include <QtCore/QMetaObject>
#include <QtCore/QScopedValueRollback>

/// Bytes waiting for a link worker's event loop or in its device queue, counted once across the handoff.
class PostedWrites
{
public:
    /// Owned by @a worker. Posting and querying the total are thread safe.
    template <typename Worker>
    void post(Worker* worker, const QByteArray& data)
    {
        _bytes += data.size();
        const bool queued = QMetaObject::invokeMethod(
            worker,
            [this, worker, data]() {
                const QScopedValueRollback active(_activePost, qint64(data.size()));
                worker->writeData(data);
                if (_activePost) {
                    // A rejected write may return without updating the device queue.
                    _bytes -= _activePost;
                }
            },
            Qt::QueuedConnection);
        if (!queued) {
            _bytes -= data.size();
        }
    }

    qint64 bytes() const { return _bytes; }

    /// Worker thread only. The first device snapshot during a write replaces the active post in one atomic update.
    void setDeviceBytes(qint64 bytes)
    {
        const qint64 previous = std::exchange(_deviceBytes, bytes);
        _bytes += bytes - previous - std::exchange(_activePost, 0);
    }

    qint64 deviceBytes() const { return _deviceBytes; }

private:
    std::atomic<qint64> _bytes{0};
    qint64 _deviceBytes = 0;
    qint64 _activePost = 0;
};
