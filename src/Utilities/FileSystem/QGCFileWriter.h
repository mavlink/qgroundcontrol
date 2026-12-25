#pragma once

#include <atomic>
#include <functional>

#include <QtCore/QByteArray>
#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QWaitCondition>

#include "QGCMutex.h"

class QThread;

class QGCFileWriter : public QObject
{
    Q_OBJECT

public:
    explicit QGCFileWriter(QObject* parent = nullptr);
    ~QGCFileWriter() override;

    void setFilePath(const QString& path);
    QString filePath() const;

    bool isRunning() const;
    bool isOpen() const { return _isOpen.load(std::memory_order_relaxed); }
    bool hasError() const { return _hasError.load(std::memory_order_relaxed); }
    QString lastError() const;

    qint64 fileSize() const { return _fileSize.load(std::memory_order_relaxed); }
    qint64 pendingBytes() const { return _pendingBytes.load(std::memory_order_relaxed); }

    using FormatFunc = std::function<QByteArray()>;

    void write(const QByteArray& data);
    void writeDeferred(FormatFunc formatter);
    /// Waits until everything queued so far was processed; false on a timeout or when the worker ended before that.
    bool flush(int timeoutMs = 5000);
    void close();
    void clearError();

    void setMaxPendingBytes(qint64 max) { _maxPendingBytes = max; }
    qint64 maxPendingBytes() const { return _maxPendingBytes; }

signals:
    void errorOccurred(const QString& message);
    void fileSizeChanged(qint64 size);

private:
    void _workerLoop();
    void _startLocked() QGC_REQUIRES(_mutex);
    void _stop();

    struct WorkItem
    {
        QByteArray data;
        FormatFunc formatter;
    };

    mutable QGCMutex _mutex;
    QWaitCondition _condition;
    QList<WorkItem> _queue QGC_GUARDED_BY(_mutex);

    QString _filePath QGC_GUARDED_BY(_mutex);
    QString _lastError QGC_GUARDED_BY(_mutex);

    QThread* _thread QGC_GUARDED_BY(_mutex) = nullptr;
    quint64 _itemsQueued QGC_GUARDED_BY(_mutex) = 0;
    quint64 _itemsProcessed QGC_GUARDED_BY(_mutex) = 0;
    bool _workerEnded QGC_GUARDED_BY(_mutex) = false;
    std::atomic<bool> _isOpen{false};
    std::atomic<bool> _hasError{false};
    std::atomic<bool> _quit{false};
    std::atomic<qint64> _fileSize{0};
    std::atomic<qint64> _pendingBytes{0};
    qint64 _maxPendingBytes = 50LL * 1024 * 1024;
};
