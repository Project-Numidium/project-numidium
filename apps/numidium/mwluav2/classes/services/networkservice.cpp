#include "networkservice.hpp"
#include <components/misc/vector.hpp>
#include <components/sceneutil/frameloop.hpp>

#include "../../../mwbase/environment.hpp"
#include "../../../mwbase/statemanager.hpp"
#include "../../../mwbase/world.hpp"
#include "../../../mwstate/statemanagerimp.hpp"
#include "../../../mwworld/datetimemanager.hpp"
#include "../../bindingcontext.hpp"
#include "../../client.hpp"
#include "../../networkview.hpp"
#include "../../replicaworldview.hpp"
#include "worldsaves.hpp"

#include <components/debug/debuglog.hpp>
#include <components/esm/position.hpp>
#include <components/files/collections.hpp>
#include <components/files/conversion.hpp>
#include <components/misc/pathhelpers.hpp>
#include <components/misc/timeconvert.hpp>
#include <components/network/session.hpp>
#include <components/settings/values.hpp>
#include <SDL3/SDL_clipboard.h>
#include <utility>

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    namespace
    {
        int prepareNewGame(lua_State* lua);
        int enterWorld(lua_State* lua);
        int getWorlds(lua_State* lua);
        int getAddresses(lua_State* lua);
        int isValidAddress(lua_State* lua);
        int getSession(lua_State* lua);
        int saveAndEnd(lua_State* lua);
        int copyInvite(lua_State* lua);
        int getWorldName(lua_State* lua);
        int getFailureCode(lua_State* lua);
        int host(lua_State* lua);
        int singlePlayer(lua_State* lua);
        int listWorlds(lua_State* lua);
        int setStartingCell(lua_State* lua);
        int getWorldId(lua_State* lua);
        int getInviteCode(lua_State* lua);
        int join(lua_State* lua);
        int getCharacters(lua_State* lua);
        int selectCharacter(lua_State* lua);
        int createCharacter(lua_State* lua);
        int getCharacterId(lua_State* lua);
        int disconnect(lua_State* lua);
        int isConnecting(lua_State* lua);
        int isConnected(lua_State* lua);
        int isHosting(lua_State* lua);
    }

    struct NetworkService::Impl
    {
        Impl(std::vector<std::filesystem::path> content, const std::filesystem::path& userData, Runtime& runtime,
            const VFS::Manager& vfs)
            : mSession(std::move(content), userData, &runtime, &vfs)
        {
            mSession.setTrainBaseSkills(Settings::game().mTrainersTrainingSkillsBasedOnBaseSkill);
            mSession.setNormaliseRaceSpeed(Settings::game().mNormaliseRaceSpeed);
        }

        Network::Session mSession;
        WorldSaves mSaves{ mSession };
        std::unique_ptr<NetworkView> mView;
        SceneUtil::FrameLoop* mViewer = nullptr;
        std::unique_ptr<ReplicaWorldView> mScene;
        bool hasView() const { return mView || mScene; }
        bool mPlaying = false;
        bool mPaused = false;
        std::optional<std::string> mPendingWorldName;
        std::optional<Network::Session::Event> mStartupFailure;
        bool mNotifyPrepared = false;
        unsigned mSessionId = 0;
        std::vector<std::weak_ptr<UiRuntime::Screen>> mScreens;
    };

    NetworkService::NetworkService() = default;
    NetworkService::~NetworkService() = default;

    void NetworkService::initialize(const Files::Collections& files, const std::vector<std::string>& content,
        const std::filesystem::path& userData, Runtime& runtime, const VFS::Manager& vfs, const ClientRaycast& raycast)
    {
        if (mImpl)
            throw std::logic_error("Network service is already initialized");
        std::vector<std::filesystem::path> paths;
        for (const auto& name : content)
        {
            // main.cpp prepends this engine resource to the user's ordered plugin list.
            if (paths.empty() && name == "builtin.nscripts")
                continue;
            paths.push_back(files.getCollection(Misc::getFileExtension(name)).getPath(name));
        }
        mImpl = std::make_unique<Impl>(std::move(paths), userData, runtime, vfs);
        mImpl->mSession.setCast(
            [this](const Physics::Query& query) -> std::optional<Physics::Hit> { return sceneCast(query); }, raycast);
    }

    void NetworkService::useReplicaScene(SceneUtil::FrameLoop& viewer)
    {
        mImpl->mViewer = &viewer;
    }

    bool NetworkService::usesReplicaScene() const
    {
        return mImpl && mImpl->mViewer;
    }

    std::optional<Physics::Hit> NetworkService::sceneCast(const Physics::Query& query) const
    {
        if (mImpl && mImpl->mScene)
            return mImpl->mScene->cast(query);
        return mImpl && mImpl->mView ? mImpl->mView->cast(query) : std::nullopt;
    }

    std::optional<ClientHit> NetworkService::castReplica(
        const Physics::Query& query, bool ignoreActors, const ObjectFilter& filter) const
    {
        if (!mImpl || !mImpl->mScene)
            return {};
        return mImpl->mScene->castReplica(query, ignoreActors, filter);
    }

    NetworkService::Phase NetworkService::phase() const
    {
        if (!mImpl)
            return Phase::Title;
        if (mImpl->hasView())
        {
            if (!enteringWorld())
                return Phase::Leaving;
            return mImpl->mPlaying ? Phase::Playing : Phase::Prepared;
        }
        if (mImpl->mPendingWorldName || mImpl->mSession.isConnecting() || enteringWorld())
            return Phase::Preparing;
        return Phase::Title;
    }

    void NetworkService::advanceScene(Client& client, float dt, std::span<const int> presses, Misc::Vec2f look)
    {
        mImpl->mPaused = pauseRequested(client.ui());
        if (phase() != Phase::Playing || !mImpl->mScene)
            return;
        if (mImpl->mPaused)
        {
            mImpl->mScene->advancePaused(dt);
            return;
        }
        try
        {
            mImpl->mScene->advance(client, dt, presses, look);
        }
        catch (const std::exception& error)
        {
            Log(Debug::Error) << "Replica input: " << error.what();
            mImpl->mSession.disconnect(error.what());
        }
    }

    std::string NetworkService::objectId(const MWWorld::Ptr& object) const
    {
        return mImpl && mImpl->mView ? mImpl->mView->objectId(object) : std::string{};
    }

    void NetworkService::registerService(lua_State* lua, const std::shared_ptr<UiRuntime::Screen>& screen)
    {
        if (!mImpl)
            throw std::logic_error("Cannot register services before session initialization");
        mImpl->mScreens.emplace_back(screen);
        mImpl->mSaves.registerService(lua, screen);
        auto& context = getBindingContext(*screen);
        auto& session = mImpl->mSession;
        lua_newtable(lua);
        lua_pushlightuserdata(lua, &session);
        setFunction<host>(lua, "Host", 1);
        lua_pushlightuserdata(lua, &session);
        setFunction<getWorlds>(lua, "GetWorlds", 1);
        setFunction<getAddresses>(lua, "GetListenAddresses");
        setFunction<isValidAddress>(lua, "IsValidAddress");
        lua_pushlightuserdata(lua, &session);
        setFunction<getSession>(lua, "GetSessionInfo", 1);
        lua_pushlightuserdata(lua, &session);
        setFunction<saveAndEnd>(lua, "SaveAndEnd", 1);
        lua_pushlightuserdata(lua, &session);
        setFunction<copyInvite>(lua, "CopyInviteCode", 1);
        lua_pushlightuserdata(lua, &session);
        setFunction<getWorldName>(lua, "GetWorldName", 1);
        lua_pushlightuserdata(lua, &session);
        setFunction<getFailureCode>(lua, "GetFailureCode", 1);
        lua_pushlightuserdata(lua, &session);
        setFunction<singlePlayer>(lua, "StartSinglePlayer", 1);
        lua_pushlightuserdata(lua, &session);
        lua_pushlightuserdata(lua, &mImpl->mPendingWorldName);
        lua_pushboolean(lua, usesReplicaScene());
        setFunction<prepareNewGame>(lua, "PrepareNewGame", 3);
        lua_pushlightuserdata(lua, &session);
        setFunction<setStartingCell>(lua, "SetStartingCell", 1);
        lua_pushlightuserdata(lua, &session);
        setFunction<listWorlds>(lua, "GetSinglePlayerWorlds", 1);
        lua_pushlightuserdata(lua, &session);
        setFunction<enterWorld>(lua, "EnterWorld", 1);
        lua_pushlightuserdata(lua, &session);
        setFunction<getWorldId>(lua, "GetWorldId", 1);
        lua_pushlightuserdata(lua, &session);
        setFunction<getInviteCode>(lua, "GetInviteCode", 1);
        lua_pushlightuserdata(lua, &session);
        setFunction<join>(lua, "Join", 1);
        lua_pushlightuserdata(lua, &session);
        setFunction<getCharacters>(lua, "GetCharacters", 1);
        lua_pushlightuserdata(lua, &session);
        setFunction<selectCharacter>(lua, "SelectCharacter", 1);
        lua_pushlightuserdata(lua, &session);
        setFunction<createCharacter>(lua, "CreateCharacter", 1);
        lua_pushlightuserdata(lua, &session);
        setFunction<getCharacterId>(lua, "GetCharacterId", 1);
        lua_pushlightuserdata(lua, &session);
        setFunction<disconnect>(lua, "Disconnect", 1);
        lua_pushlightuserdata(lua, &session);
        setFunction<isConnecting>(lua, "IsConnecting", 1);
        lua_pushlightuserdata(lua, &session);
        setFunction<isConnected>(lua, "IsConnected", 1);
        lua_pushlightuserdata(lua, &session);
        setFunction<isHosting>(lua, "IsHosting", 1);

        const auto addSignal = [&](const char* name, std::shared_ptr<Signal>& signal) {
            signal = std::make_shared<Signal>();
            pushUserdata(lua, signalType, SignalHandle{ screen, signal });
            lua_setfield(lua, -2, name);
        };
        addSignal("CharactersReady", context.mCharactersReady);
        addSignal("CharacterRejected", context.mCharacterRejected);
        addSignal("Connected", context.mConnected);
        addSignal("WorldPrepared", context.mWorldPrepared);
        addSignal("ConnectionFailed", context.mConnectionFailed);
        addSignal("Disconnected", context.mDisconnected);
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "NetworkService");
    }

    namespace
    {
        Network::Session& session(lua_State* lua)
        {
            return *static_cast<Network::Session*>(lua_touserdata(lua, lua_upvalueindex(1)));
        }

        void requireTitle()
        {
            if (MWBase::Environment::get().getStateManager()->getState() != MWBase::StateManager::State_NoGame)
                throw std::logic_error("Leave the current world before starting another session");
        }

        int prepareNewGame(lua_State* lua)
        {
            requireTitle();
            auto& pending = *static_cast<std::optional<std::string>*>(lua_touserdata(lua, lua_upvalueindex(2)));
            if (pending || session(lua).isConnecting() || session(lua).isConnected())
                throw std::logic_error("A session is already active");
            const auto name = checkString(lua, 2);
            if (!Network::validCharacterName(name))
                throw std::invalid_argument("Invalid world name");
            if (lua_toboolean(lua, lua_upvalueindex(3)))
            {
                // Queue the session immediately so Disconnect can cancel in the same callback.
                // Content preparation still starts on the next poll, outside the script.
                session(lua).newGame({}, false, std::string(name));
            }
            else
            {
                pending = name;
                MWBase::Environment::get().getStateManager()->requestNewGame(false);
            }
            return 0;
        }

        int enterWorld(lua_State* lua)
        {
            requireTitle();
            session(lua).enterWorld();
            return 0;
        }

        int setStartingCell(lua_State* lua)
        {
            requireTitle();
            const auto name = checkString(lua, 2);
            if (name.empty())
                throw std::invalid_argument("Expected a starting cell");
            session(lua).setStartingCell(std::string(name));
            return 0;
        }

        int listWorlds(lua_State* lua)
        {
            lua_newtable(lua);
            int index = 0;
            for (const auto& id : session(lua).singlePlayerWorlds())
            {
                pushString(lua, id.toString());
                lua_rawseti(lua, -2, ++index);
            }
            return 1;
        }

        int startWorld(lua_State* lua, bool local)
        {
            requireTitle();
            const int cells = local ? 2 : 3;
            const int save = cells + 1;
            std::optional<Network::WorldId> worldId;
            if (!lua_isnoneornil(lua, save))
            {
                worldId = Network::WorldId::parse(checkString(lua, save));
                if (!worldId)
                    throw std::invalid_argument("Expected a world UUID");
            }
            std::string spawn;
            std::vector<std::string> additional;
            if (lua_istable(lua, cells))
            {
                const int count = lua_objlen(lua, cells);
                for (int i = 1; i <= count; ++i)
                {
                    lua_rawgeti(lua, cells, i);
                    if (i == 1)
                        spawn = checkString(lua, -1);
                    else
                        additional.emplace_back(checkString(lua, -1));
                    lua_pop(lua, 1);
                }
            }
            else
                spawn = checkString(lua, cells);
            if (local)
                session(lua).singlePlayer(std::move(spawn), worldId, std::move(additional),
                    lua_isnoneornil(lua, 4) ? std::string{} : std::string(checkString(lua, 4)));
            else
                session(lua).host(checkInteger<std::uint16_t>(lua, 2), std::move(spawn), worldId,
                    !lua_isnoneornil(lua, 5) && checkBoolean(lua, 5), std::move(additional),
                    lua_isnoneornil(lua, 6) ? "127.0.0.1" : std::string(checkString(lua, 6)),
                    lua_isnoneornil(lua, 7) ? std::string{} : std::string(checkString(lua, 7)),
                    !lua_isnoneornil(lua, 8) && checkBoolean(lua, 8));
            return 0;
        }

        int host(lua_State* lua)
        {
            return startWorld(lua, false);
        }

        int singlePlayer(lua_State* lua)
        {
            return startWorld(lua, true);
        }

        int getWorldId(lua_State* lua)
        {
            if (const auto assignment = session(lua).assignment())
                pushString(lua, assignment->mWorld.toString());
            else
                lua_pushnil(lua);
            return 1;
        }

        void stringField(lua_State* lua, const char* field, std::string_view value)
        {
            pushString(lua, value);
            lua_setfield(lua, -2, field);
        }

        void pushList(lua_State* lua, const std::vector<std::string>& values)
        {
            lua_createtable(lua, static_cast<int>(values.size()), 0);
            int index = 0;
            for (const auto& value : values)
            {
                pushString(lua, value);
                lua_rawseti(lua, -2, ++index);
            }
            lua_setreadonly(lua, -1, true);
        }

        int getWorlds(lua_State* lua)
        {
            requireTitle();
            lua_newtable(lua);
            int index = 0;
            for (const auto& world : session(lua).worlds())
            {
                lua_createtable(lua, 0, 9);
                stringField(lua, "Id", world.mId.toString());
                stringField(lua, "GameId", session(lua).gameId());
                stringField(lua, "Name", WorldSaves::displayName(world));
                stringField(lua, "StartingCell", world.mCell);
                stringField(lua, "Status", world.mStatus);
                lua_pushnumber(lua, static_cast<double>(world.mLastPlayed));
                lua_setfield(lua, -2, "LastPlayed");
                if (world.mLastPlayed > 0)
                    stringField(lua, "LastPlayedText", Misc::timeTToString(world.mLastPlayed, "%Y.%m.%d %T"));
                lua_pushboolean(lua, world.mPrivate);
                lua_setfield(lua, -2, "IsPrivate");
                pushList(lua, world.mFiles);
                lua_setfield(lua, -2, "Files");
                lua_setreadonly(lua, -1, true);
                lua_rawseti(lua, -2, ++index);
            }
            lua_setreadonly(lua, -1, true);
            return 1;
        }

        int getAddresses(lua_State* lua)
        {
            pushList(lua, Network::listenAddresses());
            return 1;
        }

        int isValidAddress(lua_State* lua)
        {
            const auto address = checkString(lua, 2);
            const bool listen = !lua_isnoneornil(lua, 3) && checkBoolean(lua, 3);
            lua_pushboolean(lua, Network::validAddress(std::string(address), listen));
            return 1;
        }

        int getWorldName(lua_State* lua)
        {
            pushString(lua, session(lua).worldName());
            return 1;
        }

        int getFailureCode(lua_State* lua)
        {
            pushString(lua, session(lua).failureCode());
            return 1;
        }

        int getSession(lua_State* lua)
        {
            auto& current = session(lua);
            if (!current.isConnected() || current.isSinglePlayer())
            {
                lua_pushnil(lua);
                return 1;
            }
            lua_createtable(lua, 0, 5);
            stringField(lua, "Name", current.worldName());
            stringField(lua, "Address", current.address());
            lua_pushinteger(lua, current.port());
            lua_setfield(lua, -2, "Port");
            lua_pushboolean(lua, current.isHosting());
            lua_setfield(lua, -2, "IsHost");
            lua_newtable(lua);
            int index = 0;
            const auto world = current.connectedClient().world();
            const auto local = "player:" + std::to_string(current.assignment()->mActor);
            for (const auto& [id, node] : world->objects())
            {
                const auto& state = node->mState;
                if (state.mKind != Kind::Player)
                    continue;
                lua_createtable(lua, 0, 3);
                stringField(lua, "Name", state.mName);
                lua_pushboolean(lua, state.mAttributes.contains("SessionHost"));
                lua_setfield(lua, -2, "IsHost");
                lua_pushboolean(lua, id == local);
                lua_setfield(lua, -2, "IsLocal");
                lua_setreadonly(lua, -1, true);
                lua_rawseti(lua, -2, ++index);
            }
            lua_setreadonly(lua, -1, true);
            lua_setfield(lua, -2, "Players");
            lua_setreadonly(lua, -1, true);
            return 1;
        }

        int saveAndEnd(lua_State* lua)
        {
            session(lua).saveAndDisconnect();
            return 0;
        }

        int copyInvite(lua_State* lua)
        {
            const auto invite = session(lua).inviteCode();
            lua_pushboolean(lua, invite && SDL_SetClipboardText(invite->c_str()));
            return 1;
        }

        int getInviteCode(lua_State* lua)
        {
            if (const auto invite = session(lua).inviteCode())
                pushString(lua, *invite);
            else
                lua_pushnil(lua);
            return 1;
        }

        int join(lua_State* lua)
        {
            requireTitle();
            session(lua).join(checkString(lua, 2), checkInteger<std::uint16_t>(lua, 3),
                !lua_isnoneornil(lua, 4) && checkBoolean(lua, 4),
                lua_isnoneornil(lua, 5) ? std::string{} : std::string(checkString(lua, 5)));
            return 0;
        }

        int getCharacters(lua_State* lua)
        {
            bool canCreate = false;
            const auto characters = session(lua).characters(&canCreate);
            lua_createtable(lua, static_cast<int>(characters.size()), 0);
            int index = 0;
            for (const auto& character : characters)
            {
                lua_createtable(lua, 0, 3);
                pushString(lua, character.mId.toString());
                lua_setfield(lua, -2, "Id");
                pushString(lua, character.mName);
                lua_setfield(lua, -2, "Name");
                lua_pushboolean(lua, index == 0);
                lua_setfield(lua, -2, "IsDefault");
                lua_setreadonly(lua, -1, true);
                lua_rawseti(lua, -2, ++index);
            }
            lua_setreadonly(lua, -1, true);
            lua_pushboolean(lua, canCreate);
            return 2;
        }

        int selectCharacter(lua_State* lua)
        {
            const auto id = Network::CharacterId::parse(checkString(lua, 2));
            if (!id)
                throw std::invalid_argument("Expected a character UUID");
            session(lua).selectCharacter(*id);
            return 0;
        }

        int createCharacter(lua_State* lua)
        {
            session(lua).createCharacter(checkString(lua, 2));
            return 0;
        }

        int getCharacterId(lua_State* lua)
        {
            if (const auto assignment = session(lua).assignment())
                pushString(lua, assignment->mCharacter.toString());
            else
                lua_pushnil(lua);
            return 1;
        }

        int disconnect(lua_State* lua)
        {
            session(lua).disconnect();
            return 0;
        }

        int isConnecting(lua_State* lua)
        {
            lua_pushboolean(lua, session(lua).isConnecting());
            return 1;
        }

        int isConnected(lua_State* lua)
        {
            lua_pushboolean(lua, session(lua).isConnected());
            return 1;
        }

        int isHosting(lua_State* lua)
        {
            lua_pushboolean(lua, session(lua).isHosting());
            return 1;
        }
    }

    void NetworkService::newGame(const std::string& overrideCell, bool bypass)
    {
        if (!mImpl)
            throw std::logic_error("Cannot start a world before session initialization");
        try
        {
            auto name = std::exchange(mImpl->mPendingWorldName, std::nullopt);
            std::string cell = overrideCell;
            if (!cell.empty() && !usesReplicaScene())
            {
                // Resolve named exteriors and command-line grid coordinates to a content ID.
                ESM::Position unused{};
                const auto id = MWBase::Environment::get().getWorld()->findExteriorPosition(cell, unused);
                if (!id.empty())
                    cell = id.serializeText();
            }
            mImpl->mSession.newGame(cell, bypass, std::move(name));
        }
        catch (const std::exception& error)
        {
            // Deliver synchronous startup errors through the same CLIENT signal as content load failures.
            mImpl->mStartupFailure = Network::Session::Event{ Network::Session::Event::Type::ConnectionFailed, error.what() };
        }
    }

    std::optional<NetworkService::LoadProgress> NetworkService::worldLoadProgress() const
    {
        if (!mImpl)
            return {};
        const auto& session = mImpl->mSession;
        if (mImpl->mPendingWorldName)
            return LoadProgress{ "#{NumidiumEngine:LoadingContent}", 0 };
        if (!session.isSinglePlayer())
            return {};
        if (mImpl->mNotifyPrepared)
            return LoadProgress{ "#{NumidiumEngine:WorldReady}", 1 };
        if (mImpl->hasView())
            return {};
        if (session.isConnected())
            return LoadProgress{ "#{NumidiumEngine:LoadingScene}", 0.75 };

        // Milestones, not a timer. The last quarter uses the scene loader's object counts.
        using Stage = Network::Content::LoadStage;
        const auto status = session.loadStatus();
        const auto fileProgress = [&](const char* label, double start, double end) {
            const auto& files = session.content();
            const double portion = (status.mFile + static_cast<double>(status.mFileProgress)) / files.size();
            return LoadProgress{ label, start + (end - start) * portion,
                Files::pathToUnicodeString(files.at(status.mFile).filename()) };
        };
        switch (status.mStage)
        {
            case Stage::Content:
                return LoadProgress{ "#{NumidiumEngine:LoadingContent}", 0 };
            case Stage::Records:
                return fileProgress("#{NumidiumEngine:LoadingRecords}", 0.1, 0.35);
            case Stage::Cells:
                return fileProgress("#{NumidiumEngine:LoadingCells}", 0.35, 0.5);
            case Stage::Collision:
                return LoadProgress{ "#{NumidiumEngine:LoadingCollision}", 0.5 };
            case Stage::World:
                return LoadProgress{ "#{NumidiumEngine:LoadingWorld}", 0.6 };
            case Stage::Player:
                return LoadProgress{ "#{NumidiumEngine:LoadingPlayer}", 0.7 };
        }
        return {};
    }

    bool NetworkService::enteringWorld() const
    {
        return mImpl && (mImpl->mSession.enteringWorld() || mImpl->mSession.waitingForEntry());
    }

    bool NetworkService::blocksLook() const
    {
        return enteringWorld() && mImpl->mView && mImpl->mView->blocksLook();
    }

    bool NetworkService::pauseRequested(const UiRuntime& ui) const
    {
        if (mImpl && mImpl->mSession.waitingForEntry())
            return true;
        if (!mImpl || !mImpl->hasView() || !mImpl->mSession.enteringWorld() || !mImpl->mSession.isSinglePlayer())
            return false;
        return ui.pauseRequested() || !mImpl->mSession.connectedClient().world()->mPause.expired();
    }

    void NetworkService::syncWorld(MWState::StateManager& state, Client& client)
    {
        if (!mImpl)
            return;
        auto& session = mImpl->mSession;
        mImpl->mSaves.update(!mImpl->hasView() && !state.hasWorldSession(), !usesReplicaScene());
        if (mImpl->hasView() && (!state.hasWorldSession() || phase() == Phase::Leaving))
        {
            mImpl->mNotifyPrepared = false;
            mImpl->mPlaying = false;
            mImpl->mView.reset();
            mImpl->mScene.reset();
            client.finishWorldLoading();
            client.endWorldUi();
            session.disconnect();
            if (state.hasWorldSession())
                state.requestReturnToTitle();
            return;
        }
        if (!enteringWorld())
            return;

        try
        {
            if (phase() == Phase::Playing)
            {
                if (mImpl->mScene)
                    mImpl->mScene->present(*mImpl->mViewer, client);
                return;
            }
            if (!mImpl->hasView())
            {
                if (usesReplicaScene())
                {
                    mImpl->mScene = std::make_unique<ReplicaWorldView>(*mImpl->mViewer, session, client, ++mImpl->mSessionId);
                    state.prepareReplicaSession();
                }
                else
                    mImpl->mView = std::make_unique<NetworkView>(session, state, client, ++mImpl->mSessionId);
                if (session.waitingForEntry())
                {
                    // Present the completed loading frame before handing control back to the title script.
                    mImpl->mNotifyPrepared = true;
                    return;
                }
            }

            if (std::exchange(mImpl->mNotifyPrepared, false))
            {
                client.finishWorldLoading();
                if (session.waitingForEntry())
                {
                    const auto screens = mImpl->mScreens;
                    client.runtime().withState([&](lua_State* lua) {
                        for (const auto& entry : screens)
                            if (const auto screen = entry.lock())
                                getBindingContext(*screen).mWorldPrepared->emit(lua);
                    });
                }
            }
            if (session.enteringWorld())
            {
                state.beginGameplay();
                if (mImpl->mScene)
                    mImpl->mScene->beginGameplay(client);
                else
                    mImpl->mView->beginGameplay(client);
                mImpl->mPlaying = true;
            }
        }
        catch (const std::exception& error)
        {
            Log(Debug::Error) << "World scene: " << error.what();
            session.disconnect(error.what());
            if (state.hasWorldSession())
                state.requestReturnToTitle();
        }
    }

    void NetworkService::updateInput(ControlState& state, std::span<const int> presses, Client& client)
    {
        // A skip input can request entry after this frame's scene synchronization.
        if (!mImpl || !mImpl->mView || !mImpl->mSession.enteringWorld()
            || MWBase::Environment::get().getStateManager()->getState() != MWBase::StateManager::State_Running)
            return;
        try
        {
            mImpl->mView->update(state, presses, client);
        }
        catch (const Network::ConnectionClosed& error)
        {
            // The peer can leave between the last poll and this frame's input.
            mImpl->mSession.disconnect(error.what());
        }
        catch (const std::exception& error)
        {
            Log(Debug::Error) << "World update: " << error.what();
            mImpl->mSession.disconnect(error.what());
        }
    }

    void NetworkService::update(lua_State* lua, float dt)
    {
        if (!mImpl)
            return;
        const bool paused = usesReplicaScene()
            ? mImpl->mPaused
            : mImpl->mView && MWBase::Environment::get().getWorld()->getTimeManager()->isPaused();
        const auto event = mImpl->mStartupFailure ? std::exchange(mImpl->mStartupFailure, std::nullopt)
                                                  : mImpl->mSession.poll(dt, paused);
        // PreRender sees the new equipment revision this frame, even when the inventory pauses the world.
        if (mImpl->mView && mImpl->mSession.enteringWorld())
            mImpl->mView->updatePlayerEquipment();
        if (!event)
            return;

        using Type = Network::Session::Event::Type;
        if (event->mType == Type::ConnectionFailed)
            Log(Debug::Error) << "World startup failed: " << event->mReason;
        std::erase_if(mImpl->mScreens, [](const auto& entry) { return entry.expired(); });
        const auto screens = mImpl->mScreens;
        for (const auto& entry : screens)
        {
            const auto screen = entry.lock();
            if (!screen)
                continue;
            auto& context = getBindingContext(*screen);
            switch (event->mType)
            {
                case Type::CharactersReady:
                    context.mCharactersReady->emit(lua);
                    break;
                case Type::CharacterRejected:
                    context.mCharacterRejected->emit(lua);
                    break;
                case Type::Connected:
                    context.mConnected->emit(lua);
                    break;
                case Type::ConnectionFailed:
                    context.mConnectionFailed->emit(lua, event->mReason);
                    break;
                case Type::Disconnected:
                    context.mDisconnected->emit(lua, event->mReason);
                    break;
            }
        }
    }
}
