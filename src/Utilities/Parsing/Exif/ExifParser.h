#pragma once

class QByteArray;
class QDateTime;
class QGeoCoordinate;

namespace ExifParser {

QDateTime readTime(const QByteArray& buf);
/// Writes the GPS position of @p coordinate to the JPEG in @p buf.
bool write(QByteArray& buf, const QGeoCoordinate& coordinate);

}  // namespace ExifParser
