#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QFile>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtQmlIntegration/qqmlintegration.h>

/// Records what a receiver sends, unchanged, so that a problem can be reproduced and other GNSS tools can read it.
/// It starts only when asked to, as the data tells where the receiver is, and continues when the receiver reconnects.
class GPSReceiverRecorder : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by GPSReceiver")

    // clang-format off
    Q_PROPERTY(bool    active   READ active   NOTIFY changed FINAL)
    Q_PROPERTY(QString filePath READ filePath NOTIFY changed FINAL)
    Q_PROPERTY(QString problem  READ problem  NOTIFY changed FINAL)
    // clang-format on

public:
    /// A recording that is left running stops here. A receiver that sends 5 kB/s takes about 14 hours.
    static constexpr qint64 MAX_BYTES = 256LL * 1024 * 1024;

    explicit GPSReceiverRecorder(QObject* parent = nullptr, qint64 maxBytes = MAX_BYTES);
    ~GPSReceiverRecorder() override;

    /// Records to a new file in @a directory, ending a recording in progress.
    Q_INVOKABLE bool start(const QString& directory);
    Q_INVOKABLE void stop();

    /// Appends @a data while recording.
    void write(const QByteArray& data);

    bool active() const { return _file.isOpen(); }

    /// The file being recorded, or the last one recorded.
    QString filePath() const { return _file.fileName(); }

    /// Why recording did not start or stopped by itself.
    QString problem() const { return _problem; }

signals:
    void changed();

private:
    void _end(const QString& problem);

    const qint64 _maxBytes;
    QFile _file;
    QString _problem;
};
