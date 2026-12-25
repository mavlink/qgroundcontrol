#pragma once

#include <chrono>
#include <optional>

#include <QtCore/QLoggingCategory>
#include <QtCore/QString>

#include "RecordingPlan.h"
#include "VideoReceiver.h"

/// \brief The recording a receiver was asked for, for a backend that writes the stream to files as it arrives: what
/// its recorder's reports, its sessions and the time do to the RecordingPlan.
///
/// The backend starts and ends the recording and passes on what happens. A function that returns true has changed what
/// is to be recorded: the backend then gives its recorder the plan's file and format. Reports on a file that isn't
/// recorded any more change nothing: they can arrive late.
class RecordingController
{
public:
    /// The backend's logging category: Q_DECLARE_LOGGING_CATEGORY()'s function.
    using LogCategory = const QLoggingCategory& (*)();

    explicit RecordingController(LogCategory log, std::chrono::milliseconds maxPartDuration = RecordingPlan::kMaxPartDuration);

    /// Replaces the recording there may be.
    void start(const QString& file, VideoReceiver::FileFormat format);
    /// False when there was none.
    bool end();

    /// The recording asked for, until it ends; null without one.
    const RecordingPlan* plan() const { return _plan ? &*_plan : nullptr; }

    /// Whether the recording goes to @p file now: a failure of that file ends it.
    bool recordsTo(const QString& file) const { return _plan && (_plan->currentFile() == file); }

    /// The session ended, and its file with it: the next session records to the next part, if this one got a frame.
    void onSessionEnded();
    /// Moves on to the next part once the current one has recorded for its maximum duration.
    [[nodiscard]] bool continueWhenPartDue();
    void onFileOpened(const QString& file);
    void onFileClosed(const QString& file);
    /// @p file can't take what the stream sends from now on: the next part does.
    [[nodiscard]] bool onNeedsNewFile(const QString& file);
    /// The stream can't go into @p file's container, but into @p format's.
    [[nodiscard]] bool onNeedsFormat(const QString& file, VideoReceiver::FileFormat format);

private:
    void _nextPart(RecordingPlan& plan);

    const LogCategory _log;
    const std::chrono::milliseconds _maxPartDuration;
    std::optional<RecordingPlan> _plan;
};
