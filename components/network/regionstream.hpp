#ifndef NUMIDIUM_NETWORK_REGIONSTREAM_HPP
#define NUMIDIUM_NETWORK_REGIONSTREAM_HPP

#include "actor.hpp"

#include <components/esmloader/worldcontent.hpp>

#include <condition_variable>
#include <deque>
#include <mutex>
#include <set>
#include <thread>
#include <tuple>

namespace Network
{
    // Prepared scenes are private until taken. No live objects, scripts or replication state
    // are ever touched by the worker. Mutable collision state is applied at adoption.
    struct PreparedRegion
    {
        std::shared_ptr<Physics::Scene> mScene;
        Physics::Geometry mGeometry;
        struct Door
        {
            std::string mCell;
            std::uint32_t mId;
            Physics::Transform mClosed;
            Physics::Transform mOpen;
        };
        std::vector<Door> mDoors;
    };

    PreparedRegion prepareRegion(const std::string& id, const std::set<std::string>& neighbors,
        const std::function<const EsmLoader::CellContent*(const std::string&)>& load,
        const Physics::InteractionMeshLoader& mesh, const std::optional<Physics::DynamicsSettings>& dynamics);

    class RegionStream
    {
    public:
        struct Request
        {
            std::string mId;
            std::set<std::string> mNeighbors;
        };

        explicit RegionStream(std::shared_ptr<const EsmLoader::WorldContent> content);
        ~RegionStream();
        bool changed(ActorId actor, const std::string& cell, int x, int y);
        void request(std::vector<Request> targets);
        PreparedRegion take(const std::string& id);
        void prune(const std::function<bool(ActorId)>& connected);

    private:
        void run();
        std::map<ActorId, std::tuple<std::string, int, int>> mPredictions;
        const std::shared_ptr<const EsmLoader::WorldContent> mContent;
        std::mutex mMutex;
        std::condition_variable mWake;
        std::deque<Request> mPending;
        std::string mBuilding;
        std::map<std::string, PreparedRegion> mReady;
        std::deque<std::string> mOrder;
        bool mStop = false;
        std::thread mWorker;
    };
}

#endif
