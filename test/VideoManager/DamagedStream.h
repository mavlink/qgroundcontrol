#pragma once

#include <random>

#include <QtCore/QByteArray>

/// @p bytes as a bad link or a hostile sender could leave them: with up to four bytes changed, taken out or put in, or cut
/// short.
inline QByteArray damaged(QByteArray bytes, std::mt19937& random)
{
    const auto upTo = [&random](qsizetype last) { return static_cast<qsizetype>(random() % static_cast<size_t>(last + 1)); };
    for (qsizetype changes = 1 + upTo(3); (changes > 0) && !bytes.isEmpty(); --changes) {
        const qsizetype at = upTo(bytes.size() - 1);
        const char byte = ((random() % 2) == 0) ? '\xFF' : static_cast<char>(random() & 0xFF);
        switch (random() % 8) {
        case 0:
            bytes.truncate(at);
            break;
        case 1:
            (void) bytes.remove(at, 1 + upTo(3));
            break;
        case 2:
            (void) bytes.insert(at, 1 + upTo(3), byte);
            break;
        default:
            bytes[at] = byte;
        }
    }
    return bytes;
}
