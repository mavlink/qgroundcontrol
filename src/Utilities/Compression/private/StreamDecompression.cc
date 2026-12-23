#include "StreamDecompression.h"

#include <type_traits>
#include <utility>

#include <archive_entry.h>

#include <QtCore/QFileInfo>

#include "EntryData.h"
#include "QGCFileHelper.h"

namespace LibArchive {

namespace {

/// Read the header of the single entry that a single-stream reader reads its input as
/// libarchive's raw format accepts any input that has bytes once it is decompressed, also input that no filter
/// recognizes, which it passes through unchanged. It has no entry for input that is empty once decompressed. The
/// reader reads that with libarchive's empty format, whose first header is the end of the archive. This covers
/// the stream a compressor writes for an empty file, and a file without any bytes.
/// @param hasData Set if the input is one entry, whose data can now be read
Result readStreamHeader(ArchiveReader& reader, bool& hasData)
{
    struct archive* const a = reader.handle();
    struct archive_entry* entry = nullptr;
    const int header = archive_read_next_header(a, &entry);
    if ((header != ARCHIVE_OK) && (header != ARCHIVE_EOF)) {
        return failure(Error::InvalidArchive, QStringLiteral("Failed to read header: ") + libarchiveError(a));
    }

    reader.captureFilter();
    if (archive_filter_count(a) <= 1) {
        if (Result refused = refuseStream(reader.streamStart(), "input"); !refused) {
            return refused;
        }
        qCDebug(LibArchiveLog) << "Input is not compressed: it is taken as it is";
    }
    hasData = (header == ARCHIVE_OK);
    return {};
}

/// Open a single stream, let @a copy take its data, and report the filter that decompressed it
/// @param copy Called with the reader, once it has read the header, and whether the stream holds data
template <typename Source, typename Copy>
Result readStream(const Source& source, const Copy& copy)
{
    ArchiveReader reader;
    Result read = reader.open(source, Input::Stream);
    bool hasData = false;
    if (read) {
        read = readStreamHeader(reader, hasData);
    }
    if (read) {
        read = copy(reader, hasData);
    }
    read.filterName = reader.filterName();
    return read;
}

}  // namespace

Result decompressToFile(const QString& inputPath, const QString& outputPath, const ProgressCallback& progress, qint64 maxBytes)
{
    return readStream(inputPath, [&](ArchiveReader& reader, bool hasData) {
        QGCFileHelper::ensureParentExists(outputPath);
        DataTransfer transfer = transferInto(QFileInfo(outputPath).absolutePath(), maxBytes, progress, reader.dataSize(), "Decompression error:");
        Result written = copyStreamToFile(reader, hasData, outputPath, transfer);
        if (written) {
            qCDebug(LibArchiveLog) << "Decompressed" << transfer.bytesWritten << "bytes to" << outputPath;
        }
        return written;
    });
}

template <typename Source>
Result decompressToMemory(const Source& source, qint64 maxBytes, QByteArray& data)
{
    // The caller may pass the same array as source and output, so that one is only written once the input is read
    QByteArray output;
    Result read = readStream(source, [&](ArchiveReader& reader, bool hasData) {
        DataTransfer transfer{.maxBytes = maxBytes};
        if (hasData && (archive_filter_count(reader.handle()) <= 1)) {
            if constexpr (std::is_same_v<Source, QByteArray>) {
                // Data that is not compressed is shared, not copied, if the array owns its bytes. Those of
                // QByteArray::fromRawData(), which has no capacity, are the caller's, who may free them after the call
                if (source.capacity() != 0) {
                    Result within = transfer.fits(source.size());
                    if (within) {
                        output = source;
                    }
                    return within;
                }
            } else if (transfer.fits(reader.dataSize())) {
                // The size of a file that is not compressed is the size of its data
                output.reserve(static_cast<qsizetype>(reader.dataSize()));
            }
        }
        return copyStreamData(reader, hasData, transfer, [&output](const char* block, qint64 size) {
            output.append(block, static_cast<qsizetype>(size));
            return Result{};
        });
    });
    if (!read) {
        output.clear();
    }
    data = std::move(output);
    qCDebug(LibArchiveLog) << "Decompressed to memory:" << data.size() << "bytes";
    return read;
}

// Instantiations for the two sources: a file path, and bytes in memory
template Result decompressToMemory(const QString&, qint64, QByteArray&);
template Result decompressToMemory(const QByteArray&, qint64, QByteArray&);

}  // namespace LibArchive
