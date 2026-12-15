#include "NMEASatellites.h"

#include <algorithm>
#include <utility>

#include "NMEASentence.h"

namespace {

constexpr size_t GSV_PAGE_COUNT_FIELD = 1;
constexpr size_t GSV_PAGE_NUMBER_FIELD = 2;
constexpr size_t GSV_SATELLITE_COUNT_FIELD = 3;
constexpr size_t GSV_FIRST_SATELLITE_FIELD = 4;
constexpr size_t GSV_SATELLITE_FIELDS = 4;
constexpr int GSV_SATELLITES_PER_PAGE = 4;
constexpr int MAX_GSV_PAGES = 64;
constexpr int MAX_GSV_SATELLITES = MAX_GSV_PAGES * GSV_SATELLITES_PER_PAGE;
constexpr int MAX_GSV_SIGNAL_ID = 15;

bool validNavigation(const NMEA::Sentence& input)
{
    const auto status = NMEA::navigationStatus(input);
    if (!status) {
        return false;
    }
    if (input.type() == "GGA") {
        return input.count >= NMEA::Field::GGA_MIN_FIELDS && (!status->valid || NMEA::gga(input).has_value());
    }
    if (input.type() == "GNS") {
        return input.count >= NMEA::Field::GNS_MIN_FIELDS && (!status->valid || NMEA::gns(input).has_value());
    }
    if (input.type() != "RMC" || input.count < NMEA::Field::RMC_MIN_FIELDS || !NMEA::rmcDate(input.fields[NMEA::Field::RMC_DATE])) {
        return false;
    }
    return !status->valid || NMEA::rmc(input).has_value();
}

}  // namespace

namespace NMEA {

GPSConstellation satelliteConstellation(std::string_view talker, std::optional<int> systemId, std::optional<int> satelliteId)
{
    using Constellation = GPSConstellation;
    namespace Id = SatelliteIds;
    constexpr int GPS_SYSTEM_ID = 1;
    constexpr int GLONASS_SYSTEM_ID = 2;
    constexpr int GALILEO_SYSTEM_ID = 3;
    constexpr int BEIDOU_SYSTEM_ID = 4;
    constexpr int QZSS_SYSTEM_ID = 5;
    constexpr int NAVIC_SYSTEM_ID = 6;
    constexpr int SBAS_LAST_PRN = 158;
    constexpr int QZSS_LEGACY_LAST_NMEA_ID = 200;
    constexpr int BEIDOU_UNAMBIGUOUS_FIRST_NMEA_ID = Id::QZSS_LAST_NMEA_ID + 1;

    if ((talker == "GP" || (talker == "GN" && (!systemId || *systemId == GPS_SYSTEM_ID))) && satelliteId &&
        ((*satelliteId >= Id::SBAS_FIRST_NMEA_ID && *satelliteId <= Id::SBAS_LAST_NMEA_ID) || (*satelliteId >= Id::SBAS_FIRST_PRN && *satelliteId <= SBAS_LAST_PRN))) {
        return Constellation::SBAS;
    }
    if (talker == "GP") {
        return Constellation::GPS;
    }
    if (talker == "GL") {
        return Constellation::GLONASS;
    }
    if (talker == "GA") {
        return Constellation::Galileo;
    }
    if (talker == "GB" || talker == "BD") {
        return Constellation::BeiDou;
    }
    if (talker == "GQ" || talker == "PQ" || talker == "QZ") {
        return Constellation::QZSS;
    }
    if (talker == "GI") {
        return Constellation::NavIC;
    }
    if (talker != "GN") {
        return Constellation::Unknown;
    }
    if (systemId) {
        switch (*systemId) {
        case GPS_SYSTEM_ID:
            return Constellation::GPS;
        case GLONASS_SYSTEM_ID:
            return Constellation::GLONASS;
        case GALILEO_SYSTEM_ID:
            return Constellation::Galileo;
        case BEIDOU_SYSTEM_ID:
            return Constellation::BeiDou;
        case QZSS_SYSTEM_ID:
            return Constellation::QZSS;
        case NAVIC_SYSTEM_ID:
            return Constellation::NavIC;
        default:
            return Constellation::Unknown;
        }
    }
    if (!satelliteId) {
        return Constellation::Unknown;
    }
    const int id = *satelliteId;
    // SBAS identifiers were classified above, so the remaining low range is GPS.
    if (id >= Id::FIRST_LOCAL_ID && id < Id::SBAS_FIRST_NMEA_ID) {
        return Constellation::GPS;
    }
    if (id >= Id::GLONASS_FIRST_NMEA_ID && id <= Id::GLONASS_LAST_NMEA_ID) {
        return Constellation::GLONASS;
    }
    if (id >= Id::QZSS_FIRST_NMEA_ID && id <= QZSS_LEGACY_LAST_NMEA_ID) {
        return Constellation::QZSS;
    }
    // Qt's legacy BeiDou range starts at 201; u-blox extended QZSS ends at 202.
    // Without explicit context, neither interpretation is safe for 201/202.
    if ((id >= BEIDOU_UNAMBIGUOUS_FIRST_NMEA_ID && id <= Id::BEIDOU_LEGACY_LAST_NMEA_ID) || (id >= Id::BEIDOU_EXTENDED_FIRST_NMEA_ID && id <= Id::BEIDOU_EXTENDED_LAST_NMEA_ID)) {
        return Constellation::BeiDou;
    }
    if (id >= Id::GALILEO_FIRST_NMEA_ID && id <= Id::GALILEO_LAST_NMEA_ID) {
        return Constellation::Galileo;
    }
    return Constellation::Unknown;
}

std::optional<GSV> gsv(const Sentence& input)
{
    if (input.type() != "GSV" || input.count < GSV_FIRST_SATELLITE_FIELD) {
        return {};
    }
    const auto& f = input.fields;
    const auto total = number<int>(f[GSV_PAGE_COUNT_FIELD]);
    const auto message = number<int>(f[GSV_PAGE_NUMBER_FIELD]);
    const auto count = number<int>(f[GSV_SATELLITE_COUNT_FIELD]);
    const auto system = satelliteConstellation(input.talker(), {}, {});
    if (!total || !message || !count || (system == GPSConstellation::Unknown && input.talker() != "GN") || *total < 1 || *total > MAX_GSV_PAGES || *message < 1 ||
        *message > *total || *count < 0 || *count > MAX_GSV_SATELLITES || *total != std::max(1, (*count + GSV_SATELLITES_PER_PAGE - 1) / GSV_SATELLITES_PER_PAGE)) {
        return {};
    }
    const int entries = std::min(GSV_SATELLITES_PER_PAGE, *count - (*message - 1) * GSV_SATELLITES_PER_PAGE);
    const size_t end = GSV_FIRST_SATELLITE_FIELD + entries * GSV_SATELLITE_FIELDS;
    const size_t fields = input.count - GSV_FIRST_SATELLITE_FIELD;
    const size_t satelliteSlots = fields / GSV_SATELLITE_FIELDS;
    const size_t trailingFields = fields % GSV_SATELLITE_FIELDS;
    if (satelliteSlots < static_cast<size_t>(entries) || satelliteSlots > GSV_SATELLITES_PER_PAGE || trailingFields > 1) {
        return {};
    }
    const size_t signalIndex = GSV_FIRST_SATELLITE_FIELD + satelliteSlots * GSV_SATELLITE_FIELDS;
    // Some receivers retain all four satellite slots on short or empty pages.
    for (size_t index = end; index < signalIndex; ++index) {
        if (!f[index].empty()) {
            return {};
        }
    }
    GSV result{system, *total, *message, *count};
    if (trailingFields == 1 && !f[signalIndex].empty()) {
        const auto signal = number<int>(f[signalIndex], HEX_BASE);
        if (!signal || *signal < 0 || *signal > MAX_GSV_SIGNAL_ID) {
            return {};
        }
        result.signal = *signal;
    }
    for (size_t index = GSV_FIRST_SATELLITE_FIELD; index < end; index += GSV_SATELLITE_FIELDS) {
        const auto id = number<int>(f[index]);
        if (!id || *id < 1 || *id > GPSSatellite::MAX_ID) {
            return {};
        }
        GPSSatellite satellite;
        satellite.constellation = satelliteConstellation(input.talker(), {}, *id);
        if (satellite.constellation == GPSConstellation::Unknown) {
            return {};
        }
        satellite.id = static_cast<uint16_t>(satelliteId(satellite.constellation, *id));
        const auto elevation = number<int>(f[index + 1]);
        const auto azimuth = number<int>(f[index + 2]);
        if (elevation && azimuth) {
            satellite.setDirection(*elevation, *azimuth);
        }
        const auto signal = number<int>(f[index + 3]);
        if (signal && *signal > 0 && *signal <= 99) {
            satellite.signalDbHz = static_cast<uint8_t>(*signal);
        }
        result.satellites.push_back(satellite);
    }
    return result;
}

void SatelliteAssembler::clear()
{
    *this = {};
}

void SatelliteAssembler::clearUsage()
{
    _used.clear();
    _combinedUsageUs = 0;
}

SatelliteAssembler::Update SatelliteAssembler::ingest(const Sentence& input, uint64_t receivedAtUs)
{
    Update update{false, flushDue(receivedAtUs)};
    const auto complete = [&]() {
        auto epoch = flush();
        update.completed.append(std::move(epoch));
    };
    if (input.type() != "GSA") {
        for (auto& [system, used] : _used) {
            used.open = false;
        }
    }
    if (validNavigation(input)) {
        const auto time = utcMilliseconds(input.fields[Field::UTC_TIME]);
        if (time && time != _time) {
            complete();
            _time = time;
        }
        return update;
    }
    if (input.type() == "GSV") {
        const auto parsed = gsv(input);
        if (!parsed) {
            return update;
        }
        const auto& page = *parsed;
        auto& signalReports = _views[page.constellation];
        if (page.message == 1 && signalReports[page.signal].complete()) {
            complete();
        }
        auto& report = _views[page.constellation][page.signal];
        if (page.message == 1) {
            report = {page.messages, page.satelliteCount, 1, receivedAtUs, {}};
        }
        if (report.messages != page.messages || report.count != page.satelliteCount || report.next != page.message) {
            // Keep an incomplete signal visible until the batch ends or a first page restarts it.
            report = {};
            return update;
        }
        report.satellites.insert(report.satellites.end(), page.satellites.begin(), page.satellites.end());
        report.timestamp = std::min(report.timestamp, receivedAtUs);
        ++report.next;
        update.accepted = true;
    } else if (input.type() == "GSA" && input.count >= Field::GSA_MIN_FIELDS) {
        const auto& f = input.fields;
        const auto fix = number<unsigned>(f[Field::GSA_DIMENSION]);
        if (!fix || *fix < FixDimension::NO_FIX || *fix > FixDimension::THREE_D) {
            return update;
        }
        std::optional<int> system;
        if (input.talker() == "GN" && input.count > Field::GSA_SYSTEM_ID && !f[Field::GSA_SYSTEM_ID].empty()) {
            system = number<int>(f[Field::GSA_SYSTEM_ID], HEX_BASE);
            if (!system) {
                return update;
            }
        }
        const bool combined = input.talker() == "GN" && !system;
        std::map<System, Used> reports;
        const auto explicitSystem = satelliteConstellation(input.talker(), system, {});
        if (explicitSystem != GPSConstellation::Unknown) {
            reports[{explicitSystem, false}].timestamp = receivedAtUs;
        }
        if (explicitSystem == GPSConstellation::GPS) {
            reports[{GPSConstellation::SBAS, false}].timestamp = receivedAtUs;
        }
        for (size_t index = Field::GSA_FIRST_SATELLITE; index < Field::GSA_FIRST_SATELLITE + Field::GSA_SATELLITE_SLOTS; ++index) {
            if (f[index].empty()) {
                continue;
            }
            const auto id = number<int>(f[index]);
            if (!id || *id <= 0 || *id > GPSSatellite::MAX_ID) {
                return update;
            }
            const auto constellation = satelliteConstellation(input.talker(), system, id);
            if (constellation == GPSConstellation::Unknown) {
                return update;
            }
            auto& report = reports[{constellation, combined}];
            report.timestamp = receivedAtUs;
            if (*fix != FixDimension::NO_FIX) {
                report.ids.insert(satelliteId(constellation, *id));
            }
        }
        // An unscoped GNGSA loss ends every pending group, including those split across signals.
        update.combinedFixLoss = combined && *fix == FixDimension::NO_FIX;
        if (update.combinedFixLoss) {
            for (const auto& [constellation, used] : _used) {
                reports[constellation].timestamp = receivedAtUs;
            }
        }
        if (reports.empty() && !combined) {
            return update;
        }
        const auto beginsCycle = [&](const auto& previous) {
            // Consecutive GN cycles may have no constellations in common.
            return !previous.second.open && (reports.contains(previous.first) || (combined && previous.first.combined));
        };
        if (!_views.empty() && std::ranges::any_of(_used, beginsCycle)) {
            complete();
        }
        if (combined && !_combinedUsageUs) {
            _combinedUsageUs = receivedAtUs;
        }
        for (auto& [constellation, report] : reports) {
            const auto used = _used.find(constellation);
            // A no-fix GSA ends the group even when the receiver sends no intervening time or view.
            report.open = *fix != FixDimension::NO_FIX;
            if (report.open && used != _used.end() && used->second.open) {
                used->second.ids.merge(report.ids);
            } else {
                _used[constellation] = std::move(report);
            }
        }
        update.accepted = true;
    }
    if (update.accepted) {
        if (!_batchStartedUs) {
            _batchStartedUs = receivedAtUs;
        }
        _lastAcceptedUs = receivedAtUs;
    }
    return update;
}

std::optional<uint64_t> SatelliteAssembler::deadlineUs() const
{
    if (!_batchStartedUs) {
        return std::nullopt;
    }
    return std::min(*_batchStartedUs + static_cast<uint64_t>(BATCH_TIMEOUT.count()), _lastAcceptedUs + static_cast<uint64_t>(IDLE_TIMEOUT.count()));
}

SatelliteEpoch SatelliteAssembler::flushDue(uint64_t nowUs)
{
    const auto deadline = deadlineUs();
    return deadline && nowUs >= *deadline ? flush() : SatelliteEpoch{};
}

SatelliteEpoch SatelliteAssembler::flush()
{
    _batchStartedUs.reset();
    std::map<System, GPSSatelliteSystem> systems;
    std::map<System, std::map<uint16_t, GPSSatellite>> satellites;
    uint64_t combinedViewUs = 0;
    const auto includeView = [&systems](System key, uint64_t timestamp) {
        auto& out = systems[key];
        out.inViewTimestampUs = out.inViewTimestampUs ? std::min(out.inViewTimestampUs, timestamp) : timestamp;
    };
    for (const auto& [system, signalReports] : _views) {
        const bool combined = system == GPSConstellation::Unknown;
        // A missing page on any signal makes the combined list of constellations incomplete.
        if (combined && std::ranges::any_of(signalReports, [](const auto& entry) { return !entry.second.complete(); })) {
            continue;
        }
        for (const auto& [signal, report] : signalReports) {
            if (!report.complete()) {
                continue;
            }
            if (combined) {
                combinedViewUs = combinedViewUs ? std::min(combinedViewUs, report.timestamp) : report.timestamp;
            } else {
                includeView({system, false}, report.timestamp);
                if (system == GPSConstellation::GPS) {
                    includeView({GPSConstellation::SBAS, false}, report.timestamp);
                }
            }
            for (const auto& satellite : report.satellites) {
                const System key{satellite.constellation, combined};
                if (combined) {
                    _combinedViews.insert(satellite.constellation);
                }
                includeView(key, report.timestamp);
                auto& listed = satellites[key];
                const auto [entry, added] = listed.try_emplace(satellite.id, satellite);
                if (!added) {
                    // A second signal can supply a stronger reading or a missing direction.
                    auto& known = entry->second;
                    if (!known.directionKnown && satellite.directionKnown) {
                        known.setDirection(satellite.elevationDegrees, satellite.azimuthDegrees);
                    }
                    known.signalDbHz = std::max(known.signalDbHz, satellite.signalDbHz);
                }
            }
        }
    }
    // Publish zero for omitted GN systems without retiring or refreshing any dedicated reports.
    if (combinedViewUs) {
        for (const auto system : _combinedViews) {
            const System key{system, true};
            if (!systems.contains(key)) {
                includeView(key, combinedViewUs);
            }
        }
        if (_combinedViews.empty()) {
            includeView({GPSConstellation::Unknown, true}, combinedViewUs);
        }
    }
    for (auto& [system, view] : satellites) {
        auto& out = systems[system];
        out.inView = static_cast<int>(view.size());
        out.satellites.reserve(out.inView);
        for (const auto& [id, satellite] : view) {
            out.satellites.append(satellite);
        }
    }
    for (const auto& [system, used] : _used) {
        if (system.combined) {
            _combinedUsage.insert(system.constellation);
        }
        auto& out = systems[system];
        out.inUseTimestampUs = used.timestamp;
        out.inUse = static_cast<int>(used.ids.size());
        out.usedIds = QList<int>(used.ids.begin(), used.ids.end());
    }
    if (_combinedUsageUs) {
        for (const auto system : _combinedUsage) {
            const System key{system, true};
            if (!_used.contains(key)) {
                auto& out = systems[key];
                out.inUseTimestampUs = _combinedUsageUs;
                out.inUse = 0;
            }
        }
    }
    SatelliteEpoch result;
    for (auto& [system, report] : systems) {
        report.constellation = system.constellation;
        report.combined = system.combined;
        result.push_back(std::move(report));
    }
    _views.clear();
    clearUsage();
    return result;
}

}  // namespace NMEA
