#pragma once

/// @file Formats.h
/// @brief What the formats look like, and which of them this build reads
/// @note Private to QGCCompression

#include <QtCore/QByteArray>
#include <QtCore/QByteArrayView>
#include <QtCore/QFlags>
#include <QtCore/QString>

struct archive;

namespace Compression {

/// Kind of a file, which decides how the functions read it
enum class Kind
{
    Unknown,  ///< Neither its name nor its content is recognized
    Stream,   ///< A single compressed stream
    Archive   ///< An archive of several files, possibly compressed as a whole
};

/// The formats that a build may leave out. gzip, xz and ZIP are always read
enum class OptionalFormat : unsigned
{
    Tar = 1U << 0,
    SevenZip = 1U << 1,
    Zstd = 1U << 2,
    Bzip2 = 1U << 3,
    Lz4 = 1U << 4,
    Lzma = 1U << 5  ///< Legacy .lzma streams
};
Q_DECLARE_FLAGS(OptionalFormats, OptionalFormat)
Q_DECLARE_OPERATORS_FOR_FLAGS(OptionalFormats)

/// The optional formats this build reads: those that its options enable, and of those a filter only if the
/// libarchive it runs with has its decoder, which it would otherwise run as an external program. Everything that
/// tells which formats are read asks this
OptionalFormats readFormats();

/// Whether this build reads all of the formats in @a needed
bool isBuilt(OptionalFormats needed);

/// Kind of a file from its name, or from its content if the name is not recognized and the file can be read
Kind kindOfFile(const QString& filePath);

/// Length of the suffix of a single compressed stream (".gz", ".xz", ...) that ends a file name, or 0 if none does
qsizetype compressionSuffixSize(const QString& filePath);

/// Whether the name or the content of a file shows a format that this build does not read: an archive format, or
/// the compression of an archive that is compressed as a whole
bool isFormatNotBuilt(const QString& filePath);

}  // namespace Compression

namespace LibArchive {

/// How a reader reads its input
enum class Input
{
    Stream,  ///< As a single stream (.gz, .xz, ...), with libarchive's raw format
    Archive  ///< As an archive of one of the formats this build extracts
};

/// Bytes of the start of a stream that isLegacyLzmaStream() looks at, which is more than any signature has
constexpr qsizetype kStreamStartSize = 14;

/// Register on a new libarchive reader that is not yet opened the filters and, for an archive, the archive formats
/// that this build reads
void configureReader(struct archive* a, Input input);

/// The format of a single stream, as its signature shows it
struct StreamSignature
{
    const char* format = nullptr;             ///< Name for a message, or nullptr if the data starts with no signature
    Compression::OptionalFormats needs = {};  ///< The formats a build needs to decode it, of those it may leave out

    explicit operator bool() const { return format != nullptr; }
};

/// The signature that data starts with
/// A signature is the whole magic number of a format: 1F 8B (gzip), FD 37 7A 58 5A 00 (xz), 28 B5 2F FD (Zstandard),
/// 04 22 4D 18 or 02 21 4C 18 (LZ4), 50 to 5F 2A 4D 18 (a skippable frame, which Zstandard and LZ4 share), and "BZh"
/// with a block size from 1 to 9 (bzip2). They are known in every build. A legacy lzma stream has none.
/// The one rule by which both the decompression and the kind of a file (kindOfFile()) tell a stream from data
StreamSignature streamSignature(QByteArrayView start);

/// Whether data starts like a legacy lzma stream, which has no signature
/// The conditions are those of lzma_bidder_bid() in libarchive 3.8.11, so that a build without the lzma filter
/// refuses exactly what a build with it decodes. test/Utilities/Compression/Fuzz/BidAgreement.h compares the two.
/// @param start The first kStreamStartSize bytes of the data, or all of it if it is shorter
bool isLegacyLzmaStream(QByteArrayView start);

}  // namespace LibArchive
