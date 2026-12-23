#pragma once

/// @file BidAgreement.h
/// @brief Compares the rule for legacy lzma streams that QGCCompression copies from libarchive with libarchive itself
///
/// A legacy lzma stream has no signature. A build without its decoder refuses such a stream by a copy of the conditions
/// of libarchive's bidder (LibArchive::isLegacyLzmaStream()). Only a build with the decoder can ask libarchive itself,
/// which happens here: the copy must hold for the streams that libarchive takes, and only for those.

#include <QtCore/QByteArray>
#include <QtCore/QList>
#include <QtCore/QString>

namespace BidAgreement {

/// How the copied rule and libarchive disagree on @a input, or an empty string, also in a build without the decoder
QString disagreement(const QByteArray& input);

/// Inputs on the edges of the copied rule: properties and dictionary sizes of legacy lzma headers
QList<QByteArray> edgeInputs();

}  // namespace BidAgreement
