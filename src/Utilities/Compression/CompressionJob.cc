#include "CompressionJob.h"

#include <utility>

#include <QtCore/QCoreApplication>
#include <QtCore/QThreadPool>

#include "Compression.h"
#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(CompressionJobLog, "Utilities.CompressionJob")

namespace {

/// Two threads: an operation is bound by the disk, so more would not make the jobs faster, and a second one lets a
/// short decompression run beside a long extraction
class CompressionJobThreadPool : public QThreadPool
{
public:
    CompressionJobThreadPool()
    {
        setMaxThreadCount(2);
        setObjectName(QStringLiteral("CompressionJob"));
    }
};

Q_GLOBAL_STATIC(CompressionJobThreadPool, compressionJobThreadPool)

/// Progress of an operation, from 0.0 to 1.0
qreal progressOf(qint64 bytesProcessed, qint64 totalBytes)
{
    if (totalBytes > 0) {
        return static_cast<qreal>(bytesProcessed) / static_cast<qreal>(totalBytes);
    }
    // Unknown total: grows towards one half
    const qreal megabytes = static_cast<qreal>(bytesProcessed) / 1048576.0;
    return 0.5 * (1.0 - (1.0 / (1.0 + megabytes)));
}

/// Run an operation, which receives a progress callback that returns false once the job is cancelled
BackgroundJob* startJob(QObject* context, std::function<Compression::Outcome(const Compression::ProgressCallback&)> operation, CompressionJob::Callback done)
{
    const auto work = [operation = std::move(operation)](BackgroundJob::Control& control) {
        const auto progressCallback = [&control](qint64 bytesProcessed, qint64 totalBytes) {
            if (control.isCancelled()) {
                return false;
            }
            control.setProgress(progressOf(bytesProcessed, totalBytes));
            return true;
        };

        Compression::Outcome outcome{.error = Compression::Error::InternalError, .message = QCoreApplication::translate("Compression", "Internal error")};
        try {
            outcome = operation(progressCallback);
        } catch (const std::exception& e) {
            // An exception thrown by an entry filter ends its extraction
            qCDebug(CompressionJobLog) << "Exception during compression operation:" << e.what();
            outcome.detail = QString::fromUtf8(e.what());
        } catch (...) {
            // Also what is no std::exception: the work of a job must not throw
            qCDebug(CompressionJobLog) << "Exception of an unknown type during compression operation";
        }

        if (outcome) {
            control.setProgress(1.0);
        }
        return outcome;
    };
    return BackgroundJob::start(context, CompressionJob::threadPool(), work, [done = std::move(done)](const Compression::Outcome& outcome) {
        qCDebug(CompressionJobLog) << "Operation finished:" << outcome.error << outcome.message;
        if (done) {
            done(outcome);
        }
    });
}

}  // namespace

namespace CompressionJob {

BackgroundJob* startExtraction(QObject* context, const QString& archivePath, const QString& outputDirectoryPath, Compression::ExtractOptions options, Callback done)
{
    qCDebug(CompressionJobLog) << "Extracting" << archivePath << "to" << outputDirectoryPath;

    return startJob(
        context,
        [archivePath, outputDirectoryPath, options = std::move(options)](const Compression::ProgressCallback& progress) {
            Compression::ExtractOptions jobOptions = options;
            jobOptions.progress = [&progress, &callerProgress = options.progress](qint64 bytesProcessed, qint64 totalBytes) {
                return progress(bytesProcessed, totalBytes) && (!callerProgress || callerProgress(bytesProcessed, totalBytes));
            };
            return Compression::extractArchive(archivePath, outputDirectoryPath, jobOptions);
        },
        std::move(done));
}

BackgroundJob* startDecompression(QObject* context, const QString& inputPath, const QString& outputPath, qint64 maxBytes, Callback done)
{
    qCDebug(CompressionJobLog) << "Decompressing" << inputPath << "to" << outputPath;

    return startJob(
        context,
        [inputPath, outputPath, maxBytes](const Compression::ProgressCallback& progress) { return Compression::decompressFileToFile(inputPath, outputPath, progress, maxBytes); },
        std::move(done));
}

QThreadPool* threadPool()
{
    return compressionJobThreadPool();
}

}  // namespace CompressionJob
