#pragma once

#include <QtCore/QList>

#include "TerrainDataMonitor.h"

/// A terrain data monitor whose server and tile cache answer as a unit test tells them to
class ScriptedTerrainDataMonitor : public TerrainDataMonitor
{
public:
    /// @param cacheUpdate what the tile cache answers; nothing when it fails
    explicit ScriptedTerrainDataMonitor(std::optional<TerrainCacheUpdate> cacheUpdate = TerrainCacheUpdate{})
        : _cacheUpdate(cacheUpdate)
    {}

    /// What the server answers to each check in turn; nothing when it is not reached. A check
    /// with no answer listed waits for answerHeldCheck().
    QList<std::optional<QByteArray>> fetches;
    int fetchCount = 0;
    QStringList versionsGiven;

    /// Has the check succeed, as when the server is reached at startup
    void succeedCheck()
    {
        fetches = {QByteArray(R"({"version": "1.0.1"})")};
        check();
    }

    void answerHeldCheck(std::optional<QByteArray> tileJson)
    {
        const auto done = std::move(_heldFetch);
        _heldFetch = nullptr;
        if (done) {
            done(tileJson);
        }
    }

protected:
    void _fetchTileJson(std::function<void(std::optional<QByteArray> tileJson)> done) override
    {
        fetchCount++;
        if (fetches.isEmpty()) {
            _heldFetch = std::move(done);
            return;
        }
        done(fetches.takeFirst());
    }

    void _updateCachedVersion(const QString& version,
                              std::function<void(std::optional<TerrainCacheUpdate> update)> done) override
    {
        versionsGiven.append(version);
        done(_cacheUpdate);
    }

private:
    const std::optional<TerrainCacheUpdate> _cacheUpdate;
    std::function<void(std::optional<QByteArray> tileJson)> _heldFetch;
};
