#pragma once

#include <memory>
#include <utility>

#include <QtCore/QList>
#include <QtCore/QtClassHelperMacros>

/// What users of TerrainElevation hold and are answered with. Kept apart from TerrainElevation.h
/// for the headers that only keep a request as a member.

enum class TerrainStatus
{
    Ok,
    Unavailable,      ///< a tile could not be had: no connection, or the data version could not be checked
    OutsideCoverage,  ///< a coordinate is invalid, or beyond the latitude the tiles reach (TerrainSample::kMaxLatitude)
};

struct TerrainHeights
{
    TerrainStatus status = TerrainStatus::Unavailable;
    QList<double> heights;  ///< meters above mean sea level, one per coordinate asked for; empty unless ok()

    bool ok() const { return status == TerrainStatus::Ok; }
};

struct TerrainPathHeights
{
    /// The heights between two consecutive coordinates of the path, both included
    struct Segment
    {
        double distanceBetween = 0;  ///< meters between one height and the next
        QList<double> heights;
    };

    TerrainStatus status = TerrainStatus::Unavailable;
    QList<Segment> segments;  ///< one fewer than the coordinates of the path; empty unless ok()

    bool ok() const { return status == TerrainStatus::Ok; }
};

/// A request made of TerrainElevation, for as long as its answer is wanted. Destroying it or
/// assigning another request to it cancels it: its callback is then never called. Keep it as a
/// member, so that asking again drops the answer to the previous question.
class TerrainRequest
{
public:
    TerrainRequest() = default;

    ~TerrainRequest() { cancel(); }

    TerrainRequest(TerrainRequest&& other) noexcept = default;

    TerrainRequest& operator=(TerrainRequest&& other) noexcept
    {
        if (this != &other) {
            cancel();
            _finished = std::move(other._finished);
        }
        return *this;
    }

    /// True until the request is answered or cancelled
    bool isActive() const { return _finished && !*_finished; }

    void cancel()
    {
        if (_finished) {
            *_finished = true;
            _finished.reset();
        }
    }

private:
    Q_DISABLE_COPY(TerrainRequest)
    friend class TerrainElevation;

    explicit TerrainRequest(std::shared_ptr<bool> finished)
        : _finished(std::move(finished))
    {}

    std::shared_ptr<bool> _finished;  ///< shared with the queued request, which sets it as it answers
};
