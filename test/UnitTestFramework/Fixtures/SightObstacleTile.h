#pragma once

#include <QtCore/QBuffer>
#include <QtCore/QCryptographicHash>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtGui/QImage>

#include "TerrainTile.h"

namespace TestFixtures {

/// Write a single tile and the matching coverage manifest to a test's temporary directory.
inline bool writeSightObstacleTile(const QDir& folder, TerrainTile::Key key, const QImage& layer)
{
    const QString directory = QStringLiteral("%1/%2").arg(TerrainTile::kZoom).arg(key.x);
    const QString name = directory + QStringLiteral("/%1.png").arg(key.y);
    QBuffer png;
    if (!folder.mkpath(directory) || !png.open(QIODevice::WriteOnly) || !layer.save(&png, "PNG")) {
        return false;
    }
    QFile tile(folder.filePath(name));
    if (!tile.open(QIODevice::WriteOnly) || (tile.write(png.data()) != png.size())) {
        return false;
    }

    const QString checksum = QString::fromLatin1(QCryptographicHash::hash(png.data(), QCryptographicHash::Sha256).toHex());
    const QJsonObject manifest{
        {QStringLiteral("format"), QStringLiteral("qgc-sight-rgba-v1")}, {QStringLiteral("zoom"), TerrainTile::kZoom}, {QStringLiteral("tiles"), QJsonObject{{name, checksum}}}};
    const QByteArray bytes = QJsonDocument(manifest).toJson();
    QFile coverage(folder.filePath(QStringLiteral("coverage.json")));
    return coverage.open(QIODevice::WriteOnly) && (coverage.write(bytes) == bytes.size());
}

}  // namespace TestFixtures
