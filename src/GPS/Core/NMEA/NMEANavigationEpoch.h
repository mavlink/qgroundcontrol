#pragma once

#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string_view>

#include <QtCore/QFlags>

#include "GPSReceiverReports.h"
#include "NMEASentence.h"

namespace NMEA {

struct NavigationEpoch
{
    std::optional<int> timeMs;
    /// Receipt of the first GGA or GNS, or of the sentence that declared a fix loss.
    uint64_t positionReceivedAtUs = 0;
    GPSFixQuality fixQuality = GPSFixQuality::Unknown;

    double latitude = NAN;
    double longitude = NAN;
    std::optional<double> altitudeMslMeters;
    std::optional<double> geoidSeparationMeters;
    std::optional<unsigned> satellitesUsed;
    std::optional<double> correctionAgeSeconds;

    std::optional<double> horizontalDop;
    std::optional<double> verticalDop;

    std::optional<double> horizontalAccuracyMeters;
    std::optional<double> verticalAccuracyMeters;

    std::optional<double> speedMetersPerSecond;
    std::optional<double> courseDegrees;

    [[nodiscard]] std::optional<double> altitudeEllipsoidMeters() const;
};

struct NavigationUpdate
{
    enum class Type
    {
        Epoch,
        FixLoss,
        RepeatedLoss,    ///< Satellite membership can recover between two losses of the same fix.
        SatelliteUsage,  ///< A count received after its position was published.
    };

    Type type = Type::Epoch;
    NavigationEpoch epoch;
    /// A position can end a waiting epoch and complete its own at the same time.
    std::optional<NavigationEpoch> preceding = std::nullopt;
};

/// Publishes one fix per GGA/GNS epoch, with the metadata that consistently follows it. Missing sentences cannot hold
/// a position past the next epoch. A fix loss is immediate and cancels any pending position.
class NavigationEpochAssembler
{
public:
    void reset();
    /// Check before updating either assembler. A delayed sentence cannot close the current satellite view.
    bool isDelayed(const NavigationSentence& input, uint64_t receivedAtUs) const;
    /// @return a fix loss, a late satellite count, or the epoch this sentence completed or ended.
    std::optional<NavigationUpdate> ingest(const NavigationSentence& input, uint64_t receivedAtUs);

private:
    /// The sentences that supplement a position.
    enum class Addition : uint8_t
    {
        RMC = 0x1,
        VTG = 0x2,
        GSA = 0x4,
        GST = 0x8,
        CombinedGNS = 0x10,
    };
    Q_DECLARE_FLAGS(Additions, Addition)

    /// The sentences that place an epoch in time and make it the current one.
    enum class Position : uint8_t
    {
        GgaFix,
        SingleGNS,
        CombinedGNS,
        RMC,
        GLL,
        Count,
    };
    using Talker = std::array<char, Sentence::TALKER_LENGTH>;

    enum class Loss : uint8_t
    {
        None,
        SingleSystem,
        Receiver,
    };

    struct StoredEpoch
    {
        bool active = false;
        NavigationEpoch epoch;
        std::array<std::optional<Talker>, static_cast<size_t>(Position::Count)> positions;
        std::optional<Talker> gstTalker;
        Additions additions;
        Additions followers;
        bool hasFix = false;
        /// As the epoch's latest GSA reported.
        bool twoDimensional = false;
        bool published = false;
        Loss loss = Loss::None;

        bool has(Position position) const { return positions[static_cast<size_t>(position)].has_value(); }
    };

    static Talker _talkerId(std::string_view talker);
    static Position _position(const Sentence& sentence);
    static bool _holds(const StoredEpoch& stored, std::optional<int> timeMs);
    static void _resetEpoch(StoredEpoch& stored, std::optional<int> timeMs);
    StoredEpoch* _positionEpoch(std::optional<int> timeMs, Position position, std::string_view talker, std::optional<NavigationEpoch>& overdue);
    std::optional<NavigationEpoch> _end(StoredEpoch& stored);
    Loss _lossScope(const Sentence& sentence, const NavigationStatus& status) const;
    bool _repeatsFixLoss(const Sentence& sentence, std::optional<int> timeMs, Loss scope);
    void _add(StoredEpoch& stored, Addition addition, uint64_t receivedAtUs) const;
    bool _complete(const StoredEpoch& stored) const;
    StoredEpoch* _joinPosition(const NavigationSentence& input, uint64_t receivedAtUs, std::optional<NavigationEpoch>& overdue);
    StoredEpoch* _joinAccuracy(const Sentence& sentence, uint64_t receivedAtUs);
    StoredEpoch* _joinUntimed(const Sentence& sentence, uint64_t receivedAtUs);

    StoredEpoch _current;
    /// Begun by a GST ahead of the GGA, GNS, RMC or GLL that makes its epoch the current one.
    StoredEpoch _ahead;
    Additions _previousFollowers;
    Additions _earlierFollowers;
    bool _previousCombinedFix = false;
    uint64_t _utcReceivedAtUs = 0;
    uint64_t _fixReceivedAtUs = 0;
    /// Interval between the last two fixes, zero while unknown.
    std::chrono::microseconds _fixInterval{0};
};

}  // namespace NMEA
