#pragma once

#include <array>
#include <cstring>
#include <limits>

#include <QtCore/QByteArray>

namespace GeoMapTest {

/// The floats of one vertex in a geometry's vertex data; NaN, which no comparison accepts, past its end
template <int FloatsPerVertex>
std::array<float, FloatsPerVertex> vertexAt(const QByteArray& data, int index)
{
    std::array<float, FloatsPerVertex> vertex;
    const qsizetype size = sizeof(vertex);
    const qsizetype offset = index * size;
    if ((offset < 0) || (data.size() < (offset + size))) {
        vertex.fill(std::numeric_limits<float>::quiet_NaN());
        return vertex;
    }
    std::memcpy(vertex.data(), data.constData() + offset, sizeof(vertex));
    return vertex;
}

}  // namespace GeoMapTest
