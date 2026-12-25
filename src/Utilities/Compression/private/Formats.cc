#include "Formats.h"

#include <algorithm>
#include <initializer_list>

#include <archive.h>

#include <QtCore/QByteArrayView>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QtEndian>

namespace Compression {

namespace {

// Content shorter than this is not recognized as an archive
constexpr qsizetype kMinMagicBytes = 6;

// Offset of the "ustar" magic in a TAR header
constexpr qsizetype kTarUstarOffset = 257;

// Bytes read from the start of a file to recognize its content: the size of a TAR header
constexpr qsizetype kHeaderBytes = 512;

/// The libarchive reader of an optional format that the build options enable
struct OptionalReader
{
    OptionalFormat format;
    bool isArchiveFormat;
    int (*registerOn)(struct archive*);
    /// Version of the decoder library that libarchive was built with, which gives nullptr without one. Not set for
    /// an archive format
    const char* (*decoderVersion)() = nullptr;
};

// Only what the options enable is named, so that libarchive links nothing else
constexpr std::initializer_list<OptionalReader> kOptionalReaders = {
#ifdef QGC_ENABLE_TAR
    {OptionalFormat::Tar, true, archive_read_support_format_tar},
#endif
#ifdef QGC_ENABLE_7ZIP
    {OptionalFormat::SevenZip, true, archive_read_support_format_7zip},
#endif
#ifdef QGC_ENABLE_ZSTD
    {OptionalFormat::Zstd, false, archive_read_support_filter_zstd, archive_libzstd_version},
#endif
#ifdef QGC_ENABLE_BZIP2
    {OptionalFormat::Bzip2, false, archive_read_support_filter_bzip2, archive_bzlib_version},
#endif
#ifdef QGC_ENABLE_LZ4
    {OptionalFormat::Lz4, false, archive_read_support_filter_lz4, archive_liblz4_version},
#endif
#ifdef QGC_ENABLE_LZMA
    {OptionalFormat::Lzma, false, archive_read_support_filter_lzma, archive_liblzma_version},
#endif
};

/// How to recognize a file of one format
struct FormatInfo
{
    Kind kind;
    QByteArrayView suffixes[3];  ///< In lower case
    /// Bytes an archive of the format starts with (TAR: see kTarUstarOffset). The content of a single stream is told
    /// by LibArchive::streamSignature(), the rule by which it is decompressed
    QByteArrayView signatures[3];
    OptionalFormats needs = {};  ///< The formats a build needs to read it, of those it may leave out
};

// Searched in this order. The compressed TAR formats come before the compressions, because their suffixes end
// with a compression suffix (.tar.gz ends with .gz). The names and signatures of every format are known, also in a
// build that does not read it.
constexpr FormatInfo kFormats[] = {
    {Kind::Archive, {".tar.gz", ".tgz"}, {}, OptionalFormat::Tar},
    {Kind::Archive, {".tar.xz", ".txz"}, {}, OptionalFormat::Tar},
    {Kind::Archive, {".tar.zst", ".tar.zstd"}, {}, OptionalFormat::Tar | OptionalFormat::Zstd},
    {Kind::Archive, {".tar.bz2", ".tbz2", ".tbz"}, {}, OptionalFormat::Tar | OptionalFormat::Bzip2},
    {Kind::Archive, {".tar.lz4"}, {}, OptionalFormat::Tar | OptionalFormat::Lz4},
    // ZIP: local file header, empty archive, spanned archive
    {Kind::Archive, {".zip"}, {"PK\x03", "PK\x05", "PK\x07"}},
    {Kind::Archive, {".7z"}, {"7z\xBC\xAF\x27\x1C"}, OptionalFormat::SevenZip},
    {Kind::Stream, {".gz", ".gzip"}, {}},
    {Kind::Stream, {".xz"}, {}},
    {Kind::Stream, {".lzma"}, {}, OptionalFormat::Lzma},
    {Kind::Stream, {".zst", ".zstd"}, {}, OptionalFormat::Zstd},
    {Kind::Stream, {".bz2", ".bzip2"}, {}, OptionalFormat::Bzip2},
    {Kind::Stream, {".lz4"}, {}, OptionalFormat::Lz4},
    {Kind::Archive, {".tar"}, {}, OptionalFormat::Tar},
};

/// Suffix of a format that ends a file name, or an empty view if none does
QByteArrayView suffixOfName(const FormatInfo& info, const QString& filePath)
{
    for (const QByteArrayView suffix : info.suffixes) {
        if (!suffix.isEmpty() && filePath.endsWith(QLatin1StringView(suffix), Qt::CaseInsensitive)) {
            return suffix;
        }
    }
    return {};
}

/// Format whose suffix ends a file name, or nullptr if no suffix does
const FormatInfo* formatOfName(const QString& filePath)
{
    for (const FormatInfo& info : kFormats) {
        if (!suffixOfName(info, filePath).isEmpty()) {
            return &info;
        }
    }
    return nullptr;
}

// The functions below are given the start of a file's content: its first kHeaderBytes, or all of it if it is shorter

/// Archive format whose signature the content starts with, or nullptr if it starts with none
const FormatInfo* archiveFormatOfData(const QByteArray& data)
{
    if (data.size() < kMinMagicBytes) {
        return nullptr;
    }
    for (const FormatInfo& info : kFormats) {
        for (const QByteArrayView signature : info.signatures) {
            if (!signature.isEmpty() && data.startsWith(signature)) {
                return &info;
            }
        }
    }
    return nullptr;
}

/// Whether the content is a TAR archive, which has its signature in the header of its first entry
bool isTarData(const QByteArray& data)
{
    return (data.size() >= kMinMagicBytes) && QByteArrayView(data).sliced(std::min<qsizetype>(kTarUstarOffset, data.size())).startsWith("ustar");
}

/// Kind of a file from the start of its content
Kind kindOfData(const QByteArray& data)
{
    // A single stream by the rule by which it is decompressed: content that the decompression takes as it is is no
    // stream, and content that it decompresses or refuses as a damaged stream is one
    if (LibArchive::streamSignature(data)) {
        return Kind::Stream;
    }
    return ((archiveFormatOfData(data) != nullptr) || isTarData(data)) ? Kind::Archive : Kind::Unknown;
}

/// The start of the content of a file, or nothing if it is not a regular file or cannot be read
/// Only a regular file is read: bytes read from a pipe are lost to the operation that reads it next
QByteArray headerOfFile(const QString& filePath)
{
    if (!QFileInfo(filePath).isFile()) {
        return {};
    }
    QFile file(filePath);
    return file.open(QIODevice::ReadOnly) ? file.read(kHeaderBytes) : QByteArray();
}

}  // namespace

OptionalFormats readFormats()
{
    static const OptionalFormats formats = [] {
        OptionalFormats read;
        for (const OptionalReader& reader : kOptionalReaders) {
            if ((reader.decoderVersion == nullptr) || (reader.decoderVersion() != nullptr)) {
                read |= reader.format;
            }
        }
        return read;
    }();
    return formats;
}

bool isBuilt(OptionalFormats needed)
{
    return (readFormats() & needed) == needed;
}

Kind kindOfFile(const QString& filePath)
{
    if (const FormatInfo* const named = formatOfName(filePath)) {
        return named->kind;
    }
    return kindOfData(headerOfFile(filePath));
}

qsizetype compressionSuffixSize(const QString& filePath)
{
    for (const FormatInfo& info : kFormats) {
        if (info.kind == Kind::Stream) {
            if (const QByteArrayView suffix = suffixOfName(info, filePath); !suffix.isEmpty()) {
                return suffix.size();
            }
        }
    }
    return 0;
}

bool isFormatNotBuilt(const QString& filePath)
{
    if (const FormatInfo* const named = formatOfName(filePath); (named != nullptr) && !isBuilt(named->needs)) {
        return true;
    }
    const QByteArray header = headerOfFile(filePath);
    if (const LibArchive::StreamSignature signature = LibArchive::streamSignature(header)) {
        return !isBuilt(signature.needs);
    }
    if (const FormatInfo* const format = archiveFormatOfData(header)) {
        return !isBuilt(format->needs);
    }
    return !readFormats().testFlag(OptionalFormat::Tar) && isTarData(header);
}

}  // namespace Compression

namespace LibArchive {

void configureReader(struct archive* a, Input input)
{
    // archive_read_support_filter_all() and _format_all() are deliberately not used: the input is
    // untrusted, and a filter without its library compiled in is decoded by an external program. The build
    // checks that libarchive has zlib and liblzma; a libarchive without them gets neither filter.
    if (archive_zlib_version() != nullptr) {
        archive_read_support_filter_gzip(a);
    }
    if (archive_liblzma_version() != nullptr) {
        archive_read_support_filter_xz(a);
    }
    const Compression::OptionalFormats read = Compression::readFormats();
    for (const Compression::OptionalReader& reader : Compression::kOptionalReaders) {
        if (read.testFlag(reader.format) && (!reader.isArchiveFormat || (input == Input::Archive))) {
            (void) reader.registerOn(a);
        }
    }

    if (input == Input::Archive) {
        archive_read_support_format_zip(a);
#ifdef Q_OS_WIN
        // A name whose charset the archive does not declare (a TAR that is not pax, a ZIP entry without the UTF-8
        // flag) is UTF-8 in practice. libarchive reads it in the charset of the C locale, which Qt makes UTF-8 on
        // every platform but Windows.
        (void) archive_read_set_options(a, "hdrcharset=UTF-8");
#endif
    } else {
        archive_read_support_format_raw(a);
        // The raw format refuses input that is empty once it is decompressed: the empty format reads that
        archive_read_support_format_empty(a);
    }
}

StreamSignature streamSignature(QByteArrayView start)
{
    using Compression::OptionalFormat;

    struct Magic
    {
        QByteArrayView bytes;
        StreamSignature signature;
    };

    constexpr Magic kMagics[] = {
        {"\x1F\x8B", {"gzip"}},
        // "\xFD7zXZ" and a zero byte. The size is explicit because a view of a literal stops at its first zero
        {{"\xFD\x37\x7A\x58\x5A\x00", 6}, {"xz"}},
        {"\x28\xB5\x2F\xFD", {"Zstandard", OptionalFormat::Zstd}},
        {"\x04\x22\x4D\x18", {"LZ4", OptionalFormat::Lz4}},
        {"\x02\x21\x4C\x18", {"LZ4", OptionalFormat::Lz4}},  // The frame of LZ4 before version 1.4
    };
    for (const Magic& magic : kMagics) {
        if (start.startsWith(magic.bytes)) {
            return magic.signature;
        }
    }
    if (start.size() < 4) {
        return {};
    }
    // A skippable frame holds data for other programs. The frame after it would tell which of the two formats it is
    if ((qFromLittleEndian<quint32>(start.data()) & 0xFFFFFFF0) == 0x184D2A50) {
        return {"Zstandard or LZ4", OptionalFormat::Zstd | OptionalFormat::Lz4};
    }
    // "BZh" alone also starts text, and the block size that follows it is a part of the signature
    if (start.startsWith("BZh") && (start.at(3) >= '1') && (start.at(3) <= '9')) {
        return {"bzip2", OptionalFormat::Bzip2};
    }
    return {};
}

bool isLegacyLzmaStream(QByteArrayView start)
{
    // libarchive bids only on that many bytes: the 13 of the header and one more
    if (start.size() < kStreamStartSize) {
        return false;
    }
    const quint8 properties = static_cast<quint8>(start.at(0));
    if (properties > (((4 * 5) + 4) * 9) + 8) {
        return false;
    }
    // The dictionary size is a power of two from 4 KiB to 128 MiB, or a whole number of MiB from 3 to 63 after one of
    // the usual properties and with an unknown uncompressed size
    const quint32 dictionarySize = qFromLittleEndian<quint32>(start.data() + 1);
    if ((dictionarySize >= 0x1000) && (dictionarySize <= 0x8000000) && ((dictionarySize & (dictionarySize - 1)) == 0)) {
        return true;
    }
    const bool usualProperties = (properties == 0x5D) || (properties == 0x5E);
    const bool unknownSize = (qFromLittleEndian<quint64>(start.data() + 5) == ~quint64{0});
    return usualProperties && unknownSize && (dictionarySize >= 0x300000) && (dictionarySize <= 0x3F00000) && ((dictionarySize & 0xFFFFF) == 0);
}

}  // namespace LibArchive
