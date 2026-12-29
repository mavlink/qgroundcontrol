#include "MMLTune.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numeric>

namespace {

constexpr uint32_t MAX_NOTE = 84;
constexpr uint32_t MAX_OCTAVE = 6;
constexpr uint32_t MIN_TEMPO = 32;
constexpr uint32_t MAX_TEMPO = 255;

class MMLParser
{
public:
    explicit MMLParser(std::string_view tune)
        : _tune(tune.substr(0, tune.find('\0')))
    {}

    enum class Step
    {
        Added,    ///< a note or rest was added
        End,      ///< the end of the tune was reached
        Invalid,  ///< something was not understood
    };

    Step next(std::vector<MMLTune::Tone>& tones);

    bool repeats() const { return _repeats; }

private:
    enum class Articulation
    {
        Normal,
        Legato,
        Staccato,
    };

    char _peek();
    uint32_t _number();
    double _dotted(double duration);
    double _rest(uint32_t length);
    bool _music();
    void _addNote(std::vector<MMLTune::Tone>& tones, uint32_t note, uint32_t length);

    /// Seconds taken by a whole note.
    double _wholeNote() const { return 240.0 / _tempo; }

    std::string_view _tune;
    size_t _pos = 0;
    uint32_t _tempo = 120;
    uint32_t _length = 4;
    uint32_t _octave = 4;
    uint32_t _volume = 255;
    Articulation _articulation = Articulation::Normal;
    bool _repeats = false;
};

/// Returns the next character in upper case without consuming it, or NUL at the end of the tune.
char MMLParser::_peek()
{
    _pos = std::min(_tune.find_first_not_of(" \t\n\v\f\r", _pos), _tune.size());
    if (_pos == _tune.size()) {
        return '\0';
    }
    const char c = _tune[_pos];
    return ((c >= 'a') && (c <= 'z')) ? static_cast<char>(c - 'a' + 'A') : c;
}

uint32_t MMLParser::_number()
{
    uint32_t value = 0;
    for (char c = _peek(); (c >= '0') && (c <= '9'); c = _peek()) {
        value = std::min<uint32_t>((value * 10) + static_cast<uint32_t>(c - '0'), UINT16_MAX);
        _pos++;
    }
    return value;
}

/// Extends duration by any dots which follow.
double MMLParser::_dotted(double duration)
{
    double extension = duration / 2.0;
    while (_peek() == '.') {
        _pos++;
        duration += extension;
        extension /= 2.0;
    }
    return duration;
}

double MMLParser::_rest(uint32_t length)
{
    return _dotted(_wholeNote() / std::max<uint32_t>(length, 1));
}

/// Handles what follows an "M". Returns false if it was not understood.
bool MMLParser::_music()
{
    const char c = _peek();
    _pos++;
    switch (c) {
    case 'N':
        _articulation = Articulation::Normal;
        return true;
    case 'L':
        _articulation = Articulation::Legato;
        return true;
    case 'S':
        _articulation = Articulation::Staccato;
        return true;
    case 'F':
        _repeats = false;
        return true;
    case 'B':
        _repeats = true;
        return true;
    default:
        return false;
    }
}

void MMLParser::_addNote(std::vector<MMLTune::Tone>& tones, uint32_t note, uint32_t length)
{
    const double period = _wholeNote() / length;
    double silence = 0.0;
    switch (_articulation) {
    case Articulation::Normal:
        silence = period / 8.0;
        break;
    case Articulation::Staccato:
        silence = period / 4.0;
        break;
    case Articulation::Legato:
        break;
    }

    tones.push_back({
        .frequency = 880.0 * std::exp2((static_cast<double>(note) - 46.0) / 12.0),
        .duration = _dotted(period - silence),
        .volume = _volume / 255.0,
    });
    if (silence > 0.0) {
        tones.push_back({.duration = silence});
    }
}

MMLParser::Step MMLParser::next(std::vector<MMLTune::Tone>& tones)
{
    // Semitones above C of the notes A to G
    static constexpr std::array<uint32_t, 7> NOTE_OFFSETS = {9, 11, 0, 2, 4, 5, 7};

    while (true) {
        const char c = _peek();
        if (c == '\0') {
            return Step::End;
        }
        _pos++;

        switch (c) {
        case 'V':
            _volume = std::min<uint32_t>(_number(), 255);
            break;
        case 'L':
            _length = _number();
            if (_length == 0) {
                return Step::Invalid;
            }
            break;
        case 'O':
            _octave = std::min(_number(), MAX_OCTAVE);
            break;
        case '<':
            if (_octave > 0) {
                _octave--;
            }
            break;
        case '>':
            if (_octave < MAX_OCTAVE) {
                _octave++;
            }
            break;
        case 'M':
            if (!_music()) {
                return Step::Invalid;
            }
            break;
        case 'T':
            _tempo = _number();
            if ((_tempo < MIN_TEMPO) || (_tempo > MAX_TEMPO)) {
                return Step::Invalid;
            }
            break;
        case 'R':
        case 'P':
            tones.push_back({.duration = _rest(_number())});
            return Step::Added;
        case 'N': {
            const uint32_t note = _number();
            if (note > MAX_NOTE) {
                return Step::Invalid;
            }
            if (note == 0) {
                tones.push_back({.duration = _rest(_length)});
            } else {
                _addNote(tones, note, _length);
            }
            return Step::Added;
        }
        case 'A':
        case 'B':
        case 'C':
        case 'D':
        case 'E':
        case 'F':
        case 'G': {
            uint32_t note = NOTE_OFFSETS[static_cast<size_t>(c - 'A')] + (_octave * 12) + 1;
            const char accidental = _peek();
            if ((accidental == '#') || (accidental == '+')) {
                _pos++;
                note = std::min(note + 1, MAX_NOTE);
            } else if (accidental == '-') {
                _pos++;
                note = std::max<uint32_t>(note - 1, 1);
            }
            const uint32_t length = _number();
            _addNote(tones, note, (length == 0) ? _length : length);
            return Step::Added;
        }
        default:
            return Step::Invalid;
        }
    }
}

}  // namespace

MMLTune MMLTune::parse(std::string_view tune)
{
    MMLTune result;
    MMLParser parser(tune);
    MMLParser::Step step = MMLParser::Step::Added;
    while (step == MMLParser::Step::Added) {
        step = parser.next(result._tones);
    }
    // ArduPilot stops, rather than repeats, a tune which it does not understand all of
    result._repeats = parser.repeats() && (step == MMLParser::Step::End);
    return result;
}

double MMLTune::duration() const
{
    return std::accumulate(_tones.cbegin(), _tones.cend(), 0.0, [](double total, const Tone& tone) { return total + tone.duration; });
}
