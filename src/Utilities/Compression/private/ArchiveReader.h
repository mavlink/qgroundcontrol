#pragma once

/// @file ArchiveReader.h
/// @brief The libarchive reader that every Compression operation reads from
/// @note Private to QGCCompression, like every header in this directory: use Compression.h

#include <memory>

#include <archive.h>

#include <QtCore/QByteArray>
#include <QtCore/QByteArrayView>
#include <QtCore/QIODevice>
#include <QtCore/QLoggingCategory>
#include <QtCore/QString>

#include "CompressionTypes.h"
#include "Formats.h"

Q_DECLARE_LOGGING_CATEGORY(LibArchiveLog)

namespace LibArchive {

class GzipCheck;

// ============================================================================
// Types (aliases of those of Compression)
// ============================================================================

using Error = Compression::Error;
using ProgressCallback = Compression::ProgressCallback;

// ============================================================================
// Results
// ============================================================================

/// What ended an operation, if its error alone does not tell the user enough
enum class Cause
{
    None,
    /// An input that could be read but that no registered format recognized, or whose start a filter found damaged:
    /// libarchive has no public error code that tells the two apart
    Unrecognized,
    FormatNotBuilt,  ///< An archive of a format that this build does not read
    NestedGzip,      ///< A gzip stream inside another stream, which no operation reads
    EntryMethod      ///< A ZIP entry compressed with a method that an extraction does not decode
};

/// How an operation, or a step of one, ended. The public function builds its Outcome from it
struct [[nodiscard]] Result
{
    Error error = Error::None;
    /// What libarchive or the system reported, in English. Becomes Outcome::detail
    QString detail = {};
    Cause cause = Cause::None;
    /// Compression filter that the reader of an operation detected (ArchiveReader::filterName()). Set by the
    /// operation, also when it fails
    QString filterName = {};
    /// Entries that an extraction skipped with a warning (Compression::Outcome::skippedEntries)
    int skippedEntries = 0;

    explicit operator bool() const { return error == Error::None; }
};

/// A failed Result, logged at debug level only: the Outcome reports it
Result failure(Error error, const QString& detail = {}, Cause cause = Cause::None);

// ============================================================================
// RAII Archive Reader
// ============================================================================

/// \brief RAII wrapper for a libarchive reader of one input
///
/// An operation creates its own reader and opens it once. The open functions create the libarchive reader and
/// register the filters and formats that this build reads (configureReader()). They refuse a gzip stream inside another
/// stream, for a single stream and an archive alike: its checksums cannot be checked (verifyInput()).
class ArchiveReader
{
public:
    ArchiveReader();
    ~ArchiveReader();

    ArchiveReader(const ArchiveReader&) = delete;
    ArchiveReader& operator=(const ArchiveReader&) = delete;

    /// Open a file or a Qt resource (:/...) for reading
    /// A file that cannot seek, such as a pipe, is read in order.
    /// @return Success, UnsupportedFormat for a gzip stream inside another stream, or InvalidArchive
    Result open(const QString& path, Input input);

    /// Open data in memory for reading
    /// @param data Archive or compressed stream (shared with the reader, not copied)
    /// @return As for a file
    Result open(const QByteArray& data, Input input);

    struct archive* handle() const { return _archive.get(); }

    /// Size in bytes of the input, for progress reporting (0 while the reader is not open)
    qint64 dataSize() const;

    /// Record the compression filter of the input
    /// libarchive knows the filter only once it has read the first header, so whoever reads the first header
    /// calls this then. The extraction does so at the first entry.
    void captureFilter();

    /// Check what libarchive does not: the checksums of an input that is a gzip stream
    /// libarchive reads the checksum and the length that end a gzip member without comparing them, so data that
    /// was changed and still inflates is not found by it. This check reads the bytes of the input, so it sees only
    /// a gzip stream that the input itself is: open() refuses one inside another stream. Call this once the input
    /// has been read with success, and before the result is committed. Any other input is sound.
    /// @return Success, or InvalidArchive if the data does not match its checksums
    Result verifyInput();

    /// Start of the input of a single stream: its first kStreamStartSize bytes, or all of a shorter input. Empty
    /// for an archive
    QByteArrayView streamStart() const { return _streamStart; }

    /// Detected compression filter: "gzip", "xz", "zstd", ... or "none"
    /// Empty if no header has been read
    QString filterName() const { return _filterName; }

private:
    struct Deleter
    {
        void operator()(struct archive* reader) const { archive_read_free(reader); }
    };

    /// Open the input for reading: a file, or a buffer of the data in memory
    /// @param what Start of the detail of a failure
    Result _open(std::unique_ptr<QIODevice> device, Input input, const QString& what, qint64 blockSize);

    // Callbacks of libarchive, whose client data is the reader
    static la_ssize_t _read(struct archive* a, void* self, const void** buffer);
    static la_int64_t _skip(struct archive* a, void* self, la_int64_t request);
    static la_int64_t _seek(struct archive* a, void* self, la_int64_t offset, int whence);

    /// Refuse a gzip stream that another filter decodes, once the reader has chosen its filters
    Result _refuseNestedGzip();

    // Declared before _archive, which reads from them, so that _archive is destroyed first
    std::unique_ptr<QIODevice> _device;  // The input
    QByteArray _streamStart;             // See streamStart()
    QByteArray _block;                   // Last handed to libarchive, which reads from it until it asks for the next
    std::unique_ptr<GzipCheck> _gzip;    // Checks the bytes that are read
    bool _readFailed = false;
    std::unique_ptr<struct archive, Deleter> _archive;
    QString _filterName;
};

// ============================================================================
// Failures
// ============================================================================

/// libarchive's message for its last failure, or a generic one if it has none
/// libarchive sets no message for some failures, such as a read callback that fails
QString libarchiveError(struct archive* a);

// ============================================================================
// Operations
// ============================================================================

// The operations in ArchiveExtraction.h and StreamDecompression.h do the work of the public functions of
// Compression.h after those have checked their arguments. Compression.h documents their behaviour. An operation reads
// its input with a reader of its own, and returns the filter it detected in Result::filterName and an error that is
// one of:
//   None               Everything requested was read to its end, and written if it was to be written
//   UnsupportedFormat  Single stream: this build cannot decode the compression of the input. Extraction: an entry
//                      of a ZIP archive is compressed with another method than store or deflate
//                      (Cause::EntryMethod). An archive whose format this build lacks fails with InvalidArchive and
//                      Cause::Unrecognized. Both: a gzip stream inside another stream (Cause::NestedGzip)
//   IoError            The output directory or a file in it could not be written
//   PermissionDenied   As IoError, because writing to the output is not permitted
//   Cancelled          The progress callback returned false
//   SizeLimitExceeded  The output is larger than maxBytes (0 = unlimited)
//   DiskSpaceExceeded  Writing to disk only: the disk has no room for the output
//   InvalidArchive     The input cannot be read or is damaged
// Result::detail holds what libarchive or the system reported, if anything. Output data is empty unless the
// operation succeeds.

}  // namespace LibArchive
