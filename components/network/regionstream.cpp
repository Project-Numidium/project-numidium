#include "regionstream.hpp"
#include <components/esmloader/tes4index.hpp>

#include <components/misc/streamingprofile.hpp>

#include <algorithm>

namespace Network
{
    PreparedRegion prepareRegion(const std::string& id, const std::set<std::string>& neighbors,
        const std::function<const EsmLoader::CellContent*(const std::string&)>& load,
        const Physics::InteractionMeshLoader& mesh, const std::optional<Physics::DynamicsSettings>& dynamics)
    {
        PreparedRegion result;
        const auto* cell = load(id);
        if (!cell || cell->mGeometry.empty())
            return {};
        std::vector<std::shared_ptr<const ESM::Pathgrid>> grids;
        unsigned terrain = 0xfff00000;
        // Character sweeps straddle seams before the player's center crosses.
        for (const auto& neighbor : neighbors)
        {
            const auto* region = neighbor == id ? cell : load(neighbor);
            if (!region)
                continue;
            if (neighbor != id && region->mPathgrid)
                grids.push_back(region->mPathgrid);
            for (const auto& body : region->mGeometry)
            {
                result.mGeometry.push_back(body);
                if (const auto door = region->mOpenDoors.find(body.mId); door != region->mOpenDoors.end())
                    result.mDoors.push_back({ neighbor, body.mId, body.mTransform, door->second });
                if (body.mId == 0)
                    result.mGeometry.back().mId = terrain++;
            }
        }
        Misc::StreamingProfile profile("physics.build", id);
        result.mScene = std::make_shared<Physics::Scene>(
            result.mGeometry, cell->mPathgrid, std::move(grids), mesh, dynamics, true);
        if (cell->mTes4 && cell->mTes4->mPathNetwork)
            result.mScene->setPathNetwork(cell->mTes4->mPathNetwork);
        return result;
    }

    RegionStream::RegionStream(std::shared_ptr<const EsmLoader::WorldContent> content)
        : mContent(std::move(content))
        , mWorker([this] { run(); })
    {
    }

    RegionStream::~RegionStream()
    {
        {
            std::lock_guard lock(mMutex);
            mStop = true;
        }
        mWake.notify_one();
        mWorker.join();
    }

    bool RegionStream::changed(ActorId actor, const std::string& cell, int x, int y)
    {
        auto& previous = mPredictions[actor];
        if (previous == std::tie(cell, x, y))
            return false;
        previous = { cell, x, y };
        return x || y;
    }

    void RegionStream::prune(const std::function<bool(ActorId)>& connected)
    {
        std::erase_if(mPredictions, [&](const auto& entry) { return !connected(entry.first); });
    }

    void RegionStream::request(std::vector<Request> targets)
    {
        std::lock_guard lock(mMutex);
        for (auto it = targets.rbegin(); it != targets.rend(); ++it)
        {
            if (mBuilding == it->mId || mReady.contains(it->mId))
                continue;
            std::erase_if(mPending, [&](const auto& pending) { return pending.mId == it->mId; });
            mPending.push_front(std::move(*it));
        }
        // Cap speculative work independently of player count and replication radius.
        while (mPending.size() > 24)
            mPending.pop_back();
        mWake.notify_one();
    }

    PreparedRegion RegionStream::take(const std::string& id)
    {
        std::lock_guard lock(mMutex);
        auto found = mReady.extract(id);
        if (!found)
            return {};
        std::erase(mOrder, id);
        return std::move(found.mapped());
    }

    void RegionStream::run()
    {
        // Private immutable collision sources are shared between overlapping 3x3 queries.
        std::map<std::string, std::shared_ptr<const EsmLoader::CellContent>> cache;
        std::deque<std::string> recent;
        const auto load = [&](const std::string& id) -> const EsmLoader::CellContent* {
            if (auto it = cache.find(id); it != cache.end())
            {
                std::erase(recent, id);
                recent.push_back(id);
                return it->second.get();
            }
            const auto name = id.substr(5);
            if (name == mContent->mCellName)
                return mContent.get();
            if (auto it = mContent->mAdditionalCells.find(ESM::RefId::deserializeText(name));
                it != mContent->mAdditionalCells.end())
                return &it->second;
            if (!mContent->mIndex || !mContent->mLoadCollision || !mContent->resolveCell(name))
                return nullptr;
            auto cell = std::make_shared<EsmLoader::CellContent>(mContent->readCell(name));
            mContent->mLoadCollision(*cell);
            recent.push_back(id);
            return cache.emplace(id, std::move(cell)).first->second.get();
        };

        for (;;)
        {
            Request next;
            {
                std::unique_lock lock(mMutex);
                mWake.wait(lock, [&] { return mStop || !mPending.empty(); });
                if (mStop)
                    return;
                next = std::move(mPending.front());
                mPending.pop_front();
                mBuilding = next.mId;
            }
            PreparedRegion prepared;
            try
            {
                Misc::StreamingProfile profile("worker.prepare", next.mId);
                prepared = prepareRegion(next.mId, next.mNeighbors, load, mContent->mLoadInteractionMesh, {});
            }
            catch (const std::exception& e)
            {
                // The authoritative load retries and reports the error if this cell is needed.
                Log(Debug::Verbose) << "Skipped speculative region " << next.mId << ": " << e.what();
            }
            while (recent.size() > 36)
            {
                cache.erase(recent.front());
                recent.pop_front();
            }

            // Release retired broadphases outside the lock and off the simulation thread.
            PreparedRegion retired;
            std::lock_guard lock(mMutex);
            mBuilding.clear();
            if (!prepared.mScene)
                continue;
            if (mOrder.size() >= 12)
            {
                retired = std::move(mReady.extract(mOrder.front()).mapped());
                mOrder.pop_front();
            }
            mOrder.push_back(next.mId);
            mReady.emplace(next.mId, std::move(prepared));
        }
    }
}
