#pragma once

/// @file CompressionJob.h
/// @brief Runs a Compression operation on a worker thread

#include <functional>

#include "BackgroundJob.h"
#include "CompressionTypes.h"

/// Each function starts a BackgroundJob, which describes how a job ends, is cancelled and reports its progress. A
/// cancelled operation stops at its next progress report: after a block of data or at an entry, as a rule within
/// milliseconds. One that is opening its input, which for a pipe waits for its writer, or that runs an entry filter,
/// takes as long, and holds the destructor of the job.
///
/// @code
/// _job = CompressionJob::startExtraction(this, archivePath, _outputDirectory, {.maxBytes = limit},
///                                        [this](const Compression::Outcome& outcome) { ... });
/// @endcode
namespace CompressionJob {

/// What a job calls with the outcome of its operation
using Callback = std::function<void(const Compression::Outcome& outcome)>;

/// Extract an archive into a new or empty directory, as Compression::extractArchive() does
/// A failed or cancelled extraction leaves nothing, as Compression::extractArchive() documents. A job that ends
/// without calling @a done after its worker has completed leaves what it extracted. Extract into a directory of
/// your own, and remove it when the job ends without calling back.
/// @param options As Compression::extractArchive() takes them. The filter and the progress callback are called
///        on the worker thread. A progress callback that returns false ends the extraction with
///        Error::Cancelled, which the job reports; the job reports its progress with progressChanged() either way
/// @return The job, already running
BackgroundJob* startExtraction(QObject* context, const QString& archivePath, const QString& outputDirectoryPath, Compression::ExtractOptions options, Callback done);

/// Decompress a file, or copy it if it is not compressed, as Compression::decompressFileToFile() does
/// A failed or cancelled decompression writes nothing, as Compression::decompressFileToFile() documents. A job that
/// ends without calling @a done after its worker has completed leaves the output. Decompress to a path of your own,
/// and remove it when the job ends without calling back.
/// @param maxBytes Largest size the decompressed file may have. Choose it for what is done with the file
/// @return The job, already running
BackgroundJob* startDecompression(QObject* context, const QString& inputPath, const QString& outputPath, qint64 maxBytes, Callback done);

/// Pool that the workers of these jobs run on, of two threads. It is apart from QThreadPool::globalInstance(): an
/// extraction can take minutes, and must not hold a thread that short work waits for
QThreadPool* threadPool();

}  // namespace CompressionJob
