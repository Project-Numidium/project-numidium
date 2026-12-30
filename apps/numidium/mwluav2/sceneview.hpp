#ifndef NUMIDIUM_MWLUAV2_SCENEVIEW_HPP
#define NUMIDIUM_MWLUAV2_SCENEVIEW_HPP

#include <components/misc/vector.hpp>
#include <components/physics/query.hpp>
#include <memory>
#include <optional>
#include <span>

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
    class SceneView
    {
    public:
        SceneView(SceneUtil::FrameLoop& viewer, Network::Session& session, Client& client, unsigned id);
        ~SceneView();
        void beginGameplay(Client& client);
        void advance(Client& client, float dt, std::span<const int> presses, Misc::Vec2f look);
        void present(SceneUtil::FrameLoop& viewer, Client& client);
        std::optional<Physics::Hit> cast(const Physics::Query& query) const;

    private:
        void draw(Client& client);
        struct Impl;
        std::unique_ptr<Impl> mImpl;
    };
}

#endif
