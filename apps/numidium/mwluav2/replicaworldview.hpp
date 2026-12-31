#ifndef NUMIDIUM_MWLUAV2_REPLICAWORLDVIEW_HPP
#define NUMIDIUM_MWLUAV2_REPLICAWORLDVIEW_HPP

#include <components/luav2/world.hpp>
#include <components/misc/vector.hpp>
#include <components/physics/query.hpp>
#include <memory>
#include <optional>
#include <span>

namespace MWRender
{
    class ReplicaActorRenderer;
}
namespace SceneUtil
{
    class FrameLoop;
}
namespace Network
{
    class Session;
}

namespace LuaV2
{
    class Client;

    // Render the assigned cell directly from the session replica without native actor adapters.
    class ReplicaWorldView
    {
    public:
        ReplicaWorldView(SceneUtil::FrameLoop& viewer, Network::Session& session, Client& client, unsigned id);
        ~ReplicaWorldView();
        void beginGameplay(Client& client);
        std::optional<ClientHit> castReplica(
            const Physics::Query& query, bool ignoreActors, const ObjectFilter& filter) const;
        void advancePaused(float dt);
        void advance(Client& client, float dt, std::span<const int> presses, Misc::Vec2f look);
        void present(SceneUtil::FrameLoop& viewer, Client& client);
        std::optional<Physics::Hit> cast(const Physics::Query& query) const;

    private:
        void draw(Client& client);
        struct Impl;
        std::unique_ptr<Impl> loadInterior(
            SceneUtil::FrameLoop& viewer, Network::Session& session, Client& client, unsigned id);
        // Rigs, mesh templates and actor poses belong to the session and survive a scene replacement.
        std::unique_ptr<MWRender::ReplicaActorRenderer> mActors;
        std::unique_ptr<Impl> mImpl;
    };
}

#endif
