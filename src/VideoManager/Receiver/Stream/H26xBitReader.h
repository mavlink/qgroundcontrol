#pragma once

#include <QtCore/QByteArrayView>
#include <QtCore/QtTypes>

/// Reads the bits of an H.264 or H.265 NAL unit's payload, without its emulation prevention.
class H26xBitReader
{
public:
    explicit H26xBitReader(QByteArrayView bytes)
        : _bytes(bytes)
    {}

    quint32 bits(int count)
    {
        quint32 value = 0;
        for (int i = 0; i < count; ++i) {
            value = (value << 1) | (_bit() ? 1U : 0U);
        }
        return value;
    }

    bool flag() { return bits(1) != 0; }

    /// An Exp-Golomb code, ue(v). The signed se(v) has the same length.
    quint32 number()
    {
        int zeros = 0;
        while (!_bit()) {
            if (_failed || (++zeros == 32)) {
                _failed = true;
                return 0;
            }
        }
        return ((1U << zeros) - 1) + bits(zeros);
    }

    int signedNumber()
    {
        const quint32 code = number();
        const int magnitude = static_cast<int>((code >> 1) + (code & 1U));
        return ((code & 1U) != 0) ? magnitude : -magnitude;
    }

    qsizetype position() const { return _position; }

    /// Read past the end, or what can't be a number.
    bool failed() const { return _failed; }

private:
    bool _bit()
    {
        if (_position >= (_bytes.size() * 8)) {
            _failed = true;
            return false;
        }
        const bool set = ((static_cast<quint8>(_bytes[_position / 8]) >> (7 - (_position % 8))) & 1U) != 0;
        ++_position;
        return set;
    }

    QByteArrayView _bytes;
    qsizetype _position = 0;
    bool _failed = false;
};
