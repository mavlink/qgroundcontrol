#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QString>

#include "CompressionTypes.h"

/// Decompression of single streams, from a file or from memory, and extraction of archives into a directory
///
/// Streams are gzip and xz, and archives ZIP. Build options add legacy lzma, Zstandard, bzip2 and LZ4 streams, and 7z
/// and TAR archives, the last also compressed as a whole. The content decides the format, and the function called
/// whether the input is read as a stream or as an archive. No external program is ever run.
///
/// - An input file can be a Qt resource (:/...), or a pipe, whose writer the operation waits for. Only 7z needs a file
///   that can seek.
/// - maxDecompressedBytes limits the size of the output (0 = unlimited). Output on disk is also limited by the free
///   space: at least a tenth of what is written stays free, or the operation fails with Error::DiskSpaceExceeded.
/// - A failure is logged at debug level only, for the caller to report. It leaves no output, on disk or in memory, but
///   directories made above the output path stay.
/// - Every function blocks, and may be called from any thread and from a callback of another operation. Callbacks run
///   on the calling thread. CompressionJob runs an operation on a worker thread.
namespace Compression {

// ============================================================================
// Kind of a File
// ============================================================================

// The name decides, in any case, and the content of a regular file only if the name is not recognized. The formats that
// a build does not read are recognized too. A file that is not recognized, or does not exist, is of neither kind.

/// Whether a file is an archive (.zip, .7z, .tar), including a TAR compressed as a whole (.tar.gz, .tgz, ...)
[[nodiscard]] bool isArchiveFile(const QString& filePath);

/// Whether a file is a single compressed stream (.gz, .gzip, .xz, .lzma, .zst, .zstd, .bz2, .bzip2, .lz4) and no archive
/// A legacy lzma stream is recognized by its name only.
[[nodiscard]] bool isCompressedFile(const QString& filePath);

/// Path a compressed file decompresses to: without its compression extension, or with ".decompressed" appended if that
/// would leave no other name. Returns @a filePath unchanged if isCompressedFile() is false
[[nodiscard]] QString strippedPath(const QString& filePath);

// ============================================================================
// Single-File Decompression
// ============================================================================

// These functions ignore the file name:
// - Input that is not compressed, such as a download that was decompressed in transit, is copied or returned unchanged,
//   and Outcome::filterName is "none". That includes empty input, ZIP and 7z archives, and input too short to hold a
//   signature. A compressed TAR gives the TAR.
// - Input that starts with the signature of a stream fails with Error::InvalidArchive if it is truncated or damaged,
//   also if only a gzip checksum does not match.
// - A stream that the build has no decoder for fails with Error::UnsupportedFormat, also inside another stream. So does,
//   in every build, a gzip stream inside another stream (data.gz.xz), whose checksum cannot be checked.

/// Decompress a file to another file
/// A file at the output path is replaced only once the output is complete. Missing directories above it are created.
/// @param outputPath strippedPath() gives the usual one. A path that names the input file fails with Error::IoError
/// @param progress Optional. Returning false cancels the operation
Outcome decompressFileToFile(const QString& inputPath, const QString& outputPath, const ProgressCallback& progress = nullptr,
                             qint64 maxDecompressedBytes = kDefaultMaxDecompressedFileBytes);

/// Read the content of a file, decompressed if it is compressed
/// @param data Receives the content
Outcome decompressFileToMemory(const QString& filePath, QByteArray& data, qint64 maxDecompressedBytes);

/// Decompress data in memory
/// Data that is not compressed is shared with @a data, not copied, unless @a data is from QByteArray::fromRawData().
/// @param decompressed Receives the decompressed data. It can be the same object as @a data
Outcome decompressDataToMemory(const QByteArray& data, QByteArray& decompressed, qint64 maxDecompressedBytes);

// ============================================================================
// Archive Extraction
// ============================================================================

/// Extract an archive into a new or empty directory
///
/// Any other output path fails with Error::IoError, and nothing is changed. The path is made absolute, and "." and ".."
/// in it are resolved by name. After a failure, also an exception that a callback throws, the output directory is
/// removed if the extraction created it, and emptied if not. Nothing guards against another process that changes it
/// during the extraction: extract into a directory that only QGC writes to.
///
/// A file that is no archive fails with Error::InvalidArchive, and so does an encrypted archive. One of a format that
/// this build does not read fails with Error::UnsupportedFormat, as does a ZIP entry that is neither stored nor
/// deflated, unless the filter refuses it.
///
/// Only files and directories inside the output directory are written. A later entry of the same name replaces an
/// earlier one, and a backslash in a name is a separator. Every system skips the same entries, with a warning, and
/// counts them in Outcome::skippedEntries:
/// - links, special files (FIFO, device node, socket) and sparse files
/// - an entry that leads outside the output directory, or a file that would take its place
/// - a name that some system cannot write as it is: a device name of Windows, a character that Windows does not allow, a
///   part that ends with a dot or a space, or one that is too long (QGCFileHelper::fileNameIssue())
/// - a path that differs from an earlier one only in case or Unicode normalisation
/// Two rules depend on the system: a path longer than it allows is skipped, and Windows skips a name that is not UTF-8.
///
/// ExtractOptions::maxBytes counts the sizes of the files, not the memory that reading takes: up to 3.4 times the size
/// of a ZIP archive for its directory, and for 7z as much as the archive declares.
Outcome extractArchive(const QString& archivePath, const QString& outputDirectoryPath, const ExtractOptions& options = {});

}  // namespace Compression
