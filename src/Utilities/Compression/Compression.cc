#include "Compression.h"

#include <filesystem>
#include <system_error>

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>

#include "ArchiveExtraction.h"
#include "Formats.h"
#include "QGCFileHelper.h"
#include "QGCLoggingCategory.h"
#include "StreamDecompression.h"

QGC_LOGGING_CATEGORY(CompressionLog, "Utilities.Compression")

namespace Compression {

namespace {

/// Check that a file exists and can be read
Outcome validateFileInput(const QString& filePath)
{
    if (!QGCFileHelper::exists(filePath)) {
        qCDebug(CompressionLog) << "File does not exist:" << filePath;
        return {.error = Error::FileNotFound, .message = QCoreApplication::translate("Compression", "File does not exist: %1").arg(filePath)};
    }
    if (!QGCFileHelper::isQtResource(filePath) && !QFileInfo(filePath).isReadable()) {
        qCDebug(CompressionLog) << "No permission to read:" << filePath;
        return {.error = Error::PermissionDenied, .message = QCoreApplication::translate("Compression", "No permission to read: %1").arg(filePath)};
    }
    return {};
}

/// Whether two paths name the same file, also through a link or in another spelling of the name
bool isSameFile(const QString& path, const QString& otherPath)
{
    std::error_code error;
    return std::filesystem::equivalent(QFileInfo(path).filesystemAbsoluteFilePath(), QFileInfo(otherPath).filesystemAbsoluteFilePath(), error) && !error;
}

/// End of the failure message of a LibArchive operation, for a failure whose cause adds to what the message says
QString failureReason(const LibArchive::Result& result)
{
    switch (result.cause) {
    case LibArchive::Cause::NestedGzip:
        return QCoreApplication::translate("Compression", ": a gzip stream inside another stream is not read", "Ends a message that tells what failed");
    case LibArchive::Cause::FormatNotBuilt:
        return QCoreApplication::translate("Compression", ": the archive format is not supported by this build", "Ends a message that tells what failed");
    case LibArchive::Cause::EntryMethod:
        return QCoreApplication::translate(
            "Compression", ": an entry is compressed with a method other than deflate, which is not extracted", "Ends a message that tells what failed");
    case LibArchive::Cause::None:
    case LibArchive::Cause::Unrecognized:
        break;
    }
    switch (result.error) {
    case Error::SizeLimitExceeded:
        return QCoreApplication::translate("Compression", ": the data is larger than the size limit", "Ends a message that tells what failed");
    case Error::Cancelled:
        return QCoreApplication::translate("Compression", ": cancelled", "Ends a message that tells what failed");
    case Error::DiskSpaceExceeded:
        return QCoreApplication::translate("Compression", ": not enough disk space", "Ends a message that tells what failed");
    case Error::PermissionDenied:
        return QCoreApplication::translate("Compression", ": no permission to write the output", "Ends a message that tells what failed");
    case Error::UnsupportedFormat:
        return QCoreApplication::translate("Compression", ": the compression is not supported by this build", "Ends a message that tells what failed");
    case Error::None:
    case Error::FileNotFound:
    case Error::InvalidArchive:
    case Error::IoError:
    case Error::InternalError:
        // The message already says that the input or the output failed
        break;
    }
    return {};
}

/// Build the Outcome of a LibArchive operation
/// @param what What could not be done, the start of the failure message
Outcome operationOutcome(const LibArchive::Result& result, const QString& what)
{
    if (result) {
        return {.filterName = result.filterName, .skippedEntries = result.skippedEntries};
    }
    return {.error = result.error, .message = what + failureReason(result), .detail = result.detail, .filterName = result.filterName, .skippedEntries = result.skippedEntries};
}

/// Why an extraction may not write into @a outputDirectoryPath, as the end of its failure message
/// @return Empty if the path does not exist or is an empty directory
QString unusableOutputDirectory(const QString& outputDirectoryPath)
{
    const QFileInfo output(outputDirectoryPath);
    if (outputDirectoryPath.isEmpty() || (output.isSymLink() && !output.exists()) || (output.exists() && !output.isDir())) {
        qCDebug(CompressionLog) << "Output path is not a directory:" << outputDirectoryPath;
        return QCoreApplication::translate("Compression", ": the output path %1 is not a directory", "Ends a message that tells what failed").arg(outputDirectoryPath);
    }
    if (!output.exists()) {
        return {};
    }
    // A directory that cannot be listed may hold files that an entry would replace
    if (!output.isReadable()) {
        qCDebug(CompressionLog) << "Output directory cannot be read:" << outputDirectoryPath;
        return QCoreApplication::translate("Compression", ": the output directory %1 cannot be read", "Ends a message that tells what failed").arg(outputDirectoryPath);
    }
    if (!QDir(outputDirectoryPath).isEmpty(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot)) {
        qCDebug(CompressionLog) << "Output directory is not empty:" << outputDirectoryPath;
        return QCoreApplication::translate("Compression", ": the output directory %1 is not empty", "Ends a message that tells what failed").arg(outputDirectoryPath);
    }
    return {};
}

}  // namespace

// ============================================================================
// Kind of a File
// ============================================================================

bool isCompressedFile(const QString& filePath)
{
    return kindOfFile(filePath) == Kind::Stream;
}

bool isArchiveFile(const QString& filePath)
{
    return kindOfFile(filePath) == Kind::Archive;
}

QString strippedPath(const QString& filePath)
{
    if (!isCompressedFile(filePath)) {
        return filePath;
    }
    const qsizetype suffixSize = compressionSuffixSize(filePath);
    const QString name = QFileInfo(filePath.chopped(suffixSize)).fileName();
    // Without its extension, a name such as ".gz" or "..gz" would be the path of a directory
    if ((suffixSize > 0) && !name.isEmpty() && (name != QLatin1String(".")) && (name != QLatin1String(".."))) {
        return filePath.chopped(suffixSize);
    }
    return filePath + QStringLiteral(".decompressed");
}

// ============================================================================
// Single-File Decompression
// ============================================================================

Outcome decompressFileToFile(const QString& inputPath, const QString& outputPath, const ProgressCallback& progress, qint64 maxDecompressedBytes)
{
    if (Outcome refused = validateFileInput(inputPath); !refused) {
        return refused;
    }

    if (isSameFile(inputPath, outputPath)) {
        qCDebug(CompressionLog) << "The output is the input file:" << inputPath;
        return {.error = Error::IoError, .message = QCoreApplication::translate("Compression", "Cannot decompress a file onto itself: %1").arg(inputPath)};
    }

    qCDebug(CompressionLog) << "Decompressing" << inputPath << "to" << outputPath;
    return operationOutcome(
        LibArchive::decompressToFile(inputPath, outputPath, progress, maxDecompressedBytes), QCoreApplication::translate("Compression", "Decompression failed: %1").arg(inputPath));
}

Outcome decompressFileToMemory(const QString& filePath, QByteArray& data, qint64 maxDecompressedBytes)
{
    data.clear();
    if (Outcome refused = validateFileInput(filePath); !refused) {
        return refused;
    }
    return operationOutcome(LibArchive::decompressToMemory(filePath, maxDecompressedBytes, data), QCoreApplication::translate("Compression", "Failed to read: %1").arg(filePath));
}

Outcome decompressDataToMemory(const QByteArray& data, QByteArray& decompressed, qint64 maxDecompressedBytes)
{
    return operationOutcome(LibArchive::decompressToMemory(data, maxDecompressedBytes, decompressed), QCoreApplication::translate("Compression", "Failed to decompress data"));
}

// ============================================================================
// Archive Extraction
// ============================================================================

Outcome extractArchive(const QString& archivePath, const QString& outputDirectoryPath, const ExtractOptions& options)
{
    if (Outcome refused = validateFileInput(archivePath); !refused) {
        return refused;
    }

    // Every step takes the directory by this one path. Until "missing" exists, the system finds no file at
    // "full/missing/..": the directory would pass as new, and after a failure "full" would be removed as created
    const QString outputPath = outputDirectoryPath.isEmpty() ? QString() : QDir::cleanPath(QFileInfo(outputDirectoryPath).absoluteFilePath());

    const QString what = QCoreApplication::translate("Compression", "Failed to extract archive: %1").arg(archivePath);
    if (const QString unusable = unusableOutputDirectory(outputPath); !unusable.isEmpty()) {
        return {.error = Error::IoError, .message = what + unusable};
    }

    LibArchive::Result extracted = LibArchive::extractArchive(archivePath, outputPath, options);
    // libarchive cannot tell an archive of a format it was built without from a file that is no archive
    if ((extracted.cause == LibArchive::Cause::Unrecognized) && isFormatNotBuilt(archivePath)) {
        extracted.error = Error::UnsupportedFormat;
        extracted.cause = LibArchive::Cause::FormatNotBuilt;
    }
    return operationOutcome(extracted, what);
}

}  // namespace Compression
