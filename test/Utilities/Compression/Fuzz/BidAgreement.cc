#include "BidAgreement.h"

#include <archive.h>

#include <QtCore/QtEndian>

#include "Formats.h"

namespace BidAgreement {

namespace {

/// Whether libarchive, with only the legacy lzma filter registered, takes @a input for a stream of it
bool libarchiveBids(const QByteArray& input)
{
    // With nothing registered but the filter, the raw format and the empty one, the reader opens any input as it is.
    // It has a filter, or fails while the filter decodes the start of the data, only if the filter took the input
    struct archive* const a = archive_read_new();
    (void) archive_read_support_filter_lzma(a);
    (void) archive_read_support_format_raw(a);
    (void) archive_read_support_format_empty(a);
    const bool opened = archive_read_open_memory(a, input.constData(), static_cast<size_t>(input.size())) == ARCHIVE_OK;
    const bool bid = !opened || (archive_filter_count(a) > 1);
    (void) archive_read_free(a);
    return bid;
}

QByteArray le32(quint32 value)
{
    QByteArray bytes(4, '\0');
    qToLittleEndian(value, bytes.data());
    return bytes;
}

QByteArray le64(quint64 value)
{
    QByteArray bytes(8, '\0');
    qToLittleEndian(value, bytes.data());
    return bytes;
}

}  // namespace

QString disagreement(const QByteArray& input)
{
    // Without its decoder, libarchive would run an external program
    if (!Compression::isBuilt(Compression::OptionalFormat::Lzma)) {
        return {};
    }
    const bool bids = libarchiveBids(input);
    if (bids == LibArchive::isLegacyLzmaStream(input.left(LibArchive::kStreamStartSize))) {
        return {};
    }
    return QStringLiteral("libarchive %1 the input for a legacy lzma stream, the copied rule does not agree (starts with %2)")
        .arg(bids ? QStringLiteral("takes") : QStringLiteral("does not take"), QString::fromLatin1(input.left(24).toHex(' ')));
}

QList<QByteArray> edgeInputs()
{
    QList<QByteArray> inputs;
    // A properties byte, the dictionary size and the uncompressed size, then data
    const QByteArray lzmaData = QByteArray::fromHex("003d8889c65436c3174fe29e63242ecb7bfc7f5aa5a6fffffc6a3000");
    for (const quint8 properties : {0x00, 0x01, 0x5C, 0x5D, 0x5E, 0x5F, 0xE0, 0xE1, 0xFF}) {
        for (const quint32 dictionary : {0U,        1U,        0x800U,     0xFFFU,     0x1000U,    0x1001U,    0x10000U,   0x2FFFFFU,  0x300000U,   0x300001U,
                                         0x380000U, 0x500000U, 0x3E00000U, 0x3F00000U, 0x3F00001U, 0x4000000U, 0x8000000U, 0x8000001U, 0x10000000U, 0xFFFFFFFFU}) {
            for (const quint64 size : {~quint64{0}, quint64{0x11}, quint64{0}}) {
                const QByteArray header = QByteArray(1, static_cast<char>(properties)) + le32(dictionary) + le64(size);
                inputs.append(header);
                inputs.append(header + lzmaData.left(1));
                inputs.append(header + lzmaData);
            }
        }
    }
    return inputs;
}

}  // namespace BidAgreement
