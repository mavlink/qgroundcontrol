#include "ArchiveReader.h"

#include <algorithm>
#include <utility>

#include <QtCore/QBuffer>
#include <QtCore/QFile>

#include "GzipCheck.h"
#include "QGCFileHelper.h"
#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(LibArchiveLog, "Utilities.LibArchive")

namespace LibArchive {

// ============================================================================
// Failures
// ============================================================================

QString libarchiveError(struct archive* a)
{
    const char* reason = archive_error_string(a);
    return ((reason != nullptr) && (*reason != '\0')) ? QString::fromUtf8(reason) : QStringLiteral("Truncated or unreadable input");
}

Result failure(Error error, const QString& detail, Cause cause)
{
    qCDebug(LibArchiveLog).noquote() << "Failed:" << error << detail;
    return {.error = error, .detail = detail, .cause = cause};
}

// ============================================================================
// ArchiveReader
// ============================================================================

ArchiveReader::ArchiveReader() = default;

ArchiveReader::~ArchiveReader() = default;

la_ssize_t ArchiveReader::_read(struct archive*, void* self, const void** buffer)
{
    auto* const reader = static_cast<ArchiveReader*>(self);
    const qint64 bytesRead = reader->_device->read(reader->_block.data(), reader->_block.size());
    if (bytesRead < 0) {
        reader->_readFailed = true;
        return ARCHIVE_FATAL;
    }
    reader->_gzip->feed(reader->_block.constData(), bytesRead);

    *buffer = reader->_block.constData();
    return static_cast<la_ssize_t>(bytesRead);
}

la_int64_t ArchiveReader::_skip(struct archive*, void* self, la_int64_t request)
{
    const auto* const reader = static_cast<ArchiveReader*>(self);
    // The bytes of a gzip member are all checked: libarchive reads them if they are not skipped
    if (reader->_gzip->inMember()) {
        return 0;
    }

    // A file can be positioned beyond its end, so skip no more than what is left. libarchive treats a short
    // skip as an archive that is cut inside the skipped data.
    QIODevice& device = *reader->_device;
    const qint64 currentPos = device.pos();
    const qint64 skipped = qBound(qint64(0), device.size() - currentPos, static_cast<qint64>(request));
    // If the seek fails, libarchive reads and discards the bytes instead
    return device.seek(currentPos + skipped) ? skipped : 0;
}

la_int64_t ArchiveReader::_seek(struct archive*, void* self, la_int64_t offset, int whence)
{
    QIODevice& device = *static_cast<ArchiveReader*>(self)->_device;

    qint64 newPos;
    switch (whence) {
    case SEEK_SET:
        newPos = offset;
        break;
    case SEEK_CUR:
        newPos = device.pos() + offset;
        break;
    case SEEK_END:
        newPos = device.size() + offset;
        break;
    default:
        return ARCHIVE_FATAL;
    }
    return device.seek(newPos) ? newPos : ARCHIVE_FATAL;
}

Result ArchiveReader::verifyInput()
{
    // Only if the input itself is gzip: the filter that reads the input is the last but one, before the input
    const int filterCount = _archive ? archive_filter_count(_archive.get()) : 0;
    if ((filterCount < 2) || (archive_filter_code(_archive.get(), filterCount - 2) != ARCHIVE_FILTER_GZIP)) {
        return {};
    }

    // libarchive can stop before the end of its input, as at the end marker of a TAR archive. What is left of
    // the member is read for its checksum, but no more than padding takes: a member that goes on beyond that
    // is not checked, so that a small archive cannot hide a long time of inflating behind its end
    constexpr qint64 kMaxUnreadSize = qint64{16} * 1024 * 1024;
    const qint64 inflatedBefore = _gzip->inflatedSize();
    while (_gzip->inMember()) {
        const qint64 bytesRead = _device->read(_block.data(), _block.size());
        if (bytesRead <= 0) {
            break;
        }
        _gzip->feed(_block.constData(), bytesRead);
        if ((_gzip->inflatedSize() - inflatedBefore) > kMaxUnreadSize) {
            qCDebug(LibArchiveLog) << "The gzip data after the end of the archive is not checked";
            return {};
        }
    }

    if (_gzip->isSound()) {
        return {};
    }
    return failure(Error::InvalidArchive, QStringLiteral("The gzip data does not match its checksum"));
}

qint64 ArchiveReader::dataSize() const
{
    return _device ? std::max<qint64>(0, _device->size()) : 0;
}

void ArchiveReader::captureFilter()
{
    // Filter 0 is the one the format reads from: the decompression, or "none" for the input itself
    const char* filter = archive_filter_name(_archive.get(), 0);
    _filterName = filter ? QString::fromUtf8(filter) : QStringLiteral("none");

    qCDebug(LibArchiveLog) << "Detected format:" << archive_format_name(_archive.get()) << "filter:" << _filterName;
}

Result ArchiveReader::_refuseNestedGzip()
{
    // Filter 0 is the one the format reads from, and the last one the input itself. GzipCheck sees the bytes of the
    // input, which only the last but one decodes: a gzip stream that another filter gives could be checked only by
    // decoding that filter a second time. Members one after another are one filter
    const int filterCount = archive_filter_count(_archive.get());
    for (int filter = 0; filter < (filterCount - 2); ++filter) {
        if (archive_filter_code(_archive.get(), filter) == ARCHIVE_FILTER_GZIP) {
            return failure(Error::UnsupportedFormat, QStringLiteral("A gzip stream inside another stream is not read: its checksum cannot be checked"), Cause::NestedGzip);
        }
    }
    return {};
}

Result ArchiveReader::open(const QString& path, Input input)
{
    const QString what = QStringLiteral("Failed to open file: %1 ").arg(path);
    // QFile handles Qt paths on every platform, and reads a Qt resource like a file
    auto file = std::make_unique<QFile>(path);
    if (!file->open(QIODevice::ReadOnly)) {
        return failure(Error::InvalidArchive, what + file->errorString());
    }
    return _open(std::move(file), input, what, static_cast<qint64>(QGCFileHelper::optimalBufferSize(path)));
}

Result ArchiveReader::open(const QByteArray& data, Input input)
{
    auto buffer = std::make_unique<QBuffer>();
    // Implicitly shared, which keeps the bytes alive as long as the reader
    buffer->setData(data);
    (void) buffer->open(QIODevice::ReadOnly);
    constexpr qint64 kMaxBlockSize = qint64{64} * 1024;
    return _open(std::move(buffer), input, QStringLiteral("Failed to open compressed data: "), std::clamp<qint64>(data.size(), 1, kMaxBlockSize));
}

Result ArchiveReader::_open(std::unique_ptr<QIODevice> device, Input input, const QString& what, qint64 blockSize)
{
    _device = std::move(device);
    _block = QByteArray(static_cast<qsizetype>(blockSize), Qt::Uninitialized);
    _gzip = std::make_unique<GzipCheck>();
    if (input == Input::Stream) {
        _streamStart = _device->peek(kStreamStartSize);
    }

    _archive.reset(archive_read_new());
    if (!_archive) {
        return failure(Error::InvalidArchive, QStringLiteral("Failed to create archive reader"));
    }
    configureReader(_archive.get(), input);

    // The seek callback lets libarchive read a ZIP archive from its central directory. Must be set before
    // opening. A file that cannot seek, such as a pipe, gets neither it nor the skip callback: libarchive then
    // reads the input in order. No open or close callback: the device is already open, and the reader closes it
    const bool canSeek = !_device->isSequential();
    if (canSeek) {
        archive_read_set_seek_callback(_archive.get(), &ArchiveReader::_seek);
    }
    if (archive_read_open2(_archive.get(), this, nullptr, &ArchiveReader::_read, canSeek ? &ArchiveReader::_skip : nullptr, nullptr) != ARCHIVE_OK) {
        return failure(Error::InvalidArchive, what + libarchiveError(_archive.get()), _readFailed ? Cause::None : Cause::Unrecognized);
    }

    return _refuseNestedGzip();
}

}  // namespace LibArchive
