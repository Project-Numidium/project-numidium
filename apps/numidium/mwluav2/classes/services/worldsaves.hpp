#ifndef NUMIDIUM_MWLUAV2_WORLDSAVES_H
#define NUMIDIUM_MWLUAV2_WORLDSAVES_H

#include "../../bindingcontext.hpp"
#include <components/network/session.hpp>

namespace LuaV2
{
    class WorldSaves
    {
    public:
        static std::string displayName(const Network::WorldSummary& world);
        explicit WorldSaves(Network::Session& session)
            : mSession(session)
        {
        }
        void registerService(lua_State* lua, const std::shared_ptr<UiRuntime::Screen>& screen);
        void update(bool atTitle, bool nativeScene);

    private:
        using Result = MWBase::StateManager::SaveResult;
        struct PendingSave
        {
            std::string mDescription;
            std::string mKind;
            std::optional<Network::SnapshotId> mOverwrite;
            std::shared_ptr<Result> mResult;
        };
        static WorldSaves& self(lua_State* lua);
        static int worlds(lua_State* lua);
        static int characters(lua_State* lua);
        static int slots(lua_State* lua);
        static int screenshot(lua_State* lua);
        static int play(lua_State* lua);
        static int save(lua_State* lua);
        static int erase(lua_State* lua);
        static int canSave(lua_State* lua);
        bool available() const;

        Network::Session& mSession;
        std::optional<Network::PlayRequest> mLoad;
        std::optional<PendingSave> mSave;
    };
}

#endif
