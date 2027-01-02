#pragma once

#include <functional>

#include <QtGui/QImage>

#include "TerrainTile.h"

/// The image of a terrain tile with the heights that @a heightAt gives for each pixel, to 1/256 of a meter
inline QImage terrariumImage(const std::function<double(int px, int py)>& heightAt, int size = TerrainTile::kSizePixels)
{
    QImage image(size, size, QImage::Format_RGB888);
    for (int py = 0; py < size; py++) {
        uchar* const row = image.scanLine(py);
        for (int px = 0; px < size; px++) {
            const int code = qRound((heightAt(px, py) + 32768.0) * 256.0);
            row[px * 3] = static_cast<uchar>((code >> 16) & 0xFF);
            row[(px * 3) + 1] = static_cast<uchar>((code >> 8) & 0xFF);
            row[(px * 3) + 2] = static_cast<uchar>(code & 0xFF);
        }
    }
    return image;
}
