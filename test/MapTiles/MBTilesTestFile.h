#pragma once

#include <utility>

#include <QtCore/QBuffer>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtGui/QImage>
#include <QtSql/QSqlQuery>

#include "QGCSqlHelper.h"

namespace MBTilesTestFile {

inline QString imageHex(const char* format = "PNG", Qt::GlobalColor color = Qt::red)
{
    QImage image(16, 16, QImage::Format_RGB32);
    image.fill(color);
    QBuffer buffer;
    if (!buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, format)) {
        return {};
    }
    return QString::fromLatin1(buffer.data().toHex().toUpper());
}

/// Makes an MBTiles file as other programs write them, then runs \a moreSql on it.
/// \a metadata has rows "('name', 'value'), ...", or is empty.
/// \a tiles has rows "(zoom, column, row, x'image in hex'), ...", whose rows count from the south.
inline bool create(const QString& path, const QString& metadata, const QString& tiles, const QStringList& moreSql = {})
{
    QStringList statements = {
        QStringLiteral("CREATE TABLE metadata (name TEXT, value TEXT)"),
        QStringLiteral("CREATE TABLE tiles (zoom_level INTEGER, tile_column INTEGER, tile_row INTEGER, tile_data BLOB)"),
        QStringLiteral("INSERT INTO tiles VALUES ") + tiles,
    };
    if (!metadata.isEmpty()) {
        statements.append(QStringLiteral("INSERT INTO metadata VALUES ") + metadata);
    }
    statements.append(moreSql);

    const QGCSqlHelper::ScopedConnection file(path, /*readOnly=*/false, QStringLiteral("MBTilesTestFile"));
    QSqlQuery query(file.database());
    for (const QString& statement : std::as_const(statements)) {
        if (!query.exec(statement)) {
            return false;
        }
    }
    return true;
}

}  // namespace MBTilesTestFile
