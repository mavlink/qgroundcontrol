#include "GPSReceiverRecorder.h"

#include <QtCore/QDateTime>
#include <QtCore/QDir>

#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(GPSReceiverRecorderLog, "GPS.Receiver.GPSReceiverRecorder")

GPSReceiverRecorder::GPSReceiverRecorder(QObject* parent, qint64 maxBytes)
    : QObject(parent)
    , _maxBytes(maxBytes)
{
    qCDebug(GPSReceiverRecorderLog) << this;
}

GPSReceiverRecorder::~GPSReceiverRecorder()
{
    qCDebug(GPSReceiverRecorderLog) << this;
}

bool GPSReceiverRecorder::start(const QString& directory)
{
    _file.close();
    const QString name = QDateTime::currentDateTime().toString(QStringLiteral("'GNSS-'yyyyMMdd-HHmmss-zzz'.gnss'"));
    _file.setFileName(QDir(directory).filePath(name));
    const bool opened = _file.open(QIODevice::WriteOnly | QIODevice::NewOnly);
    _problem = opened ? QString() : tr("Cannot record the receiver data: %1").arg(_file.errorString());
    if (!opened) {
        qCWarning(GPSReceiverRecorderLog) << "Cannot open a recording:" << _file.errorString();
        _file.setFileName({});
    }
    emit changed();
    return opened;
}

void GPSReceiverRecorder::stop()
{
    if (active()) {
        _end({});
    }
}

void GPSReceiverRecorder::write(const QByteArray& data)
{
    if (!active()) {
        return;
    }
    // Flushed so that a full disk shows at once, and a crash loses little of what led to it.
    if (_file.write(data) != data.size() || !_file.flush()) {
        qCWarning(GPSReceiverRecorderLog) << "Recording failed:" << _file.errorString();
        _end(tr("Recording stopped: %1").arg(_file.errorString()));
    } else if (_file.pos() >= _maxBytes) {
        _end(tr("Recording stopped at its size limit."));
    }
}

void GPSReceiverRecorder::_end(const QString& problem)
{
    _file.close();
    _problem = problem;
    emit changed();
}
