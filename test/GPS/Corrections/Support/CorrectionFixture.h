#pragma once

#include <chrono>
#include <optional>

#include "Corrections/Support/ScriptedCorrectionLink.h"
#include "GPSCorrectionManager.h"
#include "ManualScheduler.h"
#include "RTCM/Support/RTCMTestFrames.h"

namespace GPSTest {

inline bool advanceDiagnostics(ManualScheduler& scheduler)
{
    return scheduler.advanceBy(std::chrono::milliseconds(100));
}

inline bool advanceTick(ManualScheduler& scheduler)
{
    return scheduler.advanceBy(std::chrono::seconds(1));
}

struct CorrectionFixture
{
    struct Observation
    {
        uint16_t messageId;
        int satellites;
    };

    static constexpr auto OUTAGE = GPSCorrectionSelector::FRESHNESS_TIMEOUT + GPSCorrectionLossAlert::HOLD_OFF;

    /// Omit the synthetic source when a receiver or caster owns the registration.
    explicit CorrectionFixture(std::optional<GPSCorrectionSettings::CorrectionSource> type = GPSCorrectionSettings::Ntrip)
    {
        if (type) {
            source = corrections.openSource(*type, {});
        }
        corrections.rtcmMavlink()->setOutputProvider([this] {
            ++selections;
            QList<RTCMMAVLink::Output> outputs;
            for (auto& link : links) {
                outputs.append(link.output());
            }
            return outputs;
        });
    }

    void submit(const QByteArray& frame) { source->submit(frame, scheduler.nowMs()); }

    /// One epoch each second, with optional station or bias messages.
    bool streamFor(std::chrono::seconds duration, const QList<Observation>& observations, const QList<QByteArray>& frames = {})
    {
        for (int second = 0; second < duration.count(); ++second) {
            const auto epoch = static_cast<quint32>(scheduler.nowMs());
            for (const auto& observation : observations) {
                submit(rtcmMsmFrame(observation.messageId, observation.satellites, epoch));
            }
            for (const auto& frame : frames) {
                submit(frame);
            }
            if (!advanceTick(scheduler)) {
                return false;
            }
        }
        return true;
    }

    ManualScheduler scheduler;
    QStringList shown;
    QStringList spoken;
    int selections = 0;
    QList<ScriptedCorrectionLink> links{ScriptedCorrectionLink{}};
    GPSCorrectionManager corrections{
        nullptr, &scheduler, {.showAlert = [this](const QString& text) { shown.append(text); }, .speak = [this](const QString& text) { spoken.append(text); }}};
    std::unique_ptr<GPSCorrectionSourceHandle> source;
};

}  // namespace GPSTest
