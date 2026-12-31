#ifndef NUMIDIUM_MWLUAV2_CLASSES_SERVICES_NETWORKSERVICE_HPP
#define NUMIDIUM_MWLUAV2_CLASSES_SERVICES_NETWORKSERVICE_HPP

#include "../ui.hpp"
#include <components/luav2/world.hpp>
#include <components/misc/vector.hpp>

#include <filesystem>
#include <optional>
#include <span>

namespace SceneUtil
{
    class FrameLoop;
}
namespace MWState { class StateManager; }
namespace MWWorld { class Ptr; }

namespace VFS
{
    class Manager;
}

namespace Files
{
    class Collections;
}

namespace LuaV2
{
    class Runtime;
    class Client;
    struct ControlState;
    class NetworkService
    {
    public:
        NetworkService();
        ~NetworkService();
        void initialize(const Files::Collections& files, const std::vector<std::string>& content,
            const std::filesystem::path& userData, Runtime& runtime, const VFS::Manager& vfs,
            const ClientRaycast& raycast);
        void registerService(lua_State* lua, const std::shared_ptr<UiRuntime::Screen>& screen);
        std::string objectId(const MWWorld::Ptr& object) const;
        struct LoadProgress
        {
            const char* mLabel;
            double mFraction;
            std::string mFile{};
        };
        std::optional<LoadProgress> worldLoadProgress() const;
        void newGame(const std::string& overrideCell, bool bypass = false);
        enum class Phase
        {
            Title,
            Preparing,
            Prepared,
            Playing,
            Leaving
        };
        Phase phase() const;
        void useReplicaScene(SceneUtil::FrameLoop& viewer);
        bool usesReplicaScene() const;
        std::optional<Physics::Hit> sceneCast(const Physics::Query& query) const;
        std::optional<ClientHit> castReplica(
            const Physics::Query& query, bool ignoreActors, const ObjectFilter& filter) const;
        void advanceScene(Client& client, float dt, std::span<const int> presses, Misc::Vec2f look);
        bool enteringWorld() const;
        bool blocksLook() const;
        bool pauseRequested(const UiRuntime& ui) const;
        void syncWorld(MWState::StateManager& state, Client& client);
        void updateInput(ControlState& state, std::span<const int> presses, Client& client);
        void update(lua_State* lua, float dt);

    private:
        struct Impl;
        std::unique_ptr<Impl> mImpl;
    };
}

#endif
