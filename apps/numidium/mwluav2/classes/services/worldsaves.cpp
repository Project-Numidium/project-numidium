#include "worldsaves.hpp"
#include "contentservice.hpp"

#include "../../../mwbase/environment.hpp"
#include "../../../mwbase/world.hpp"
#include "../../../mwgui/windowmanagerimp.hpp"
#include "../../../mwrender/maprenderer.hpp"
#include "../../../mwrender/screenshotmanager.hpp"
#include "../../datatypes/imageresource.hpp"

#include <components/debug/debuglog.hpp>
#include <components/l10n/manager.hpp>
#include <components/misc/timeconvert.hpp>
#include <components/myguiplatform/myguitexture.hpp>
#include <components/settings/values.hpp>

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    void WorldSaves::registerService(lua_State* lua, const std::shared_ptr<UiRuntime::Screen>& screen)
    {
        lua_getfield(lua, -1, "SaveService");
        lua_setreadonly(lua, -1, false);
        lua_pushlightuserdata(lua, this);
        setFunction<worlds>(lua, "GetWorlds", 1);
        lua_pushlightuserdata(lua, this);
        setFunction<characters>(lua, "GetWorldCharacters", 1);
        lua_pushlightuserdata(lua, this);
        setFunction<slots>(lua, "GetSnapshots", 1);
        lua_pushlightuserdata(lua, this);
        setFunction<screenshot>(lua, "GetWorldScreenshot", 1);
        lua_pushlightuserdata(lua, this);
        setFunction<play>(lua, "PlayWorld", 1);
        lua_pushlightuserdata(lua, this);
        setFunction<canSave>(lua, "CanSnapshot", 1);
        lua_pushlightuserdata(lua, this);
        setFunction<isAutosaving>(lua, "IsAutosaving", 1);
        lua_pushlightuserdata(lua, this);
        pushUserdata(lua, screenType, screen);
        setFunction<save>(lua, "SaveSnapshot", 2);
        lua_pushlightuserdata(lua, this);
        setFunction<erase>(lua, "DeleteSnapshot", 1);
        lua_setreadonly(lua, -1, true);
        lua_pop(lua, 1);
    }

    namespace
    {
        template <class Id>
        Id uuid(lua_State* lua, int index)
        {
            auto id = Id::parse(checkString(lua, index));
            if (!id)
                throw std::invalid_argument("Invalid save identifier");
            return *id;
        }

        Network::PlayRequest request(lua_State* lua)
        {
            Network::PlayRequest result{ uuid<Network::WorldId>(lua, 2), uuid<Network::CharacterId>(lua, 3), {} };
            if (!lua_isnoneornil(lua, 4))
                result.mSnapshot = uuid<Network::SnapshotId>(lua, 4);
            return result;
        }

        void text(lua_State* lua, const char* key, std::string_view value)
        {
            pushString(lua, value);
            lua_setfield(lua, -2, key);
        }

        void number(lua_State* lua, const char* key, double value)
        {
            lua_pushnumber(lua, value);
            lua_setfield(lua, -2, key);
        }

        int failed(lua_State* lua, const char* reason)
        {
            lua_pushboolean(lua, false);
            pushString(lua, reason);
            return 2;
        }

        void profile(lua_State* lua, const Network::CharacterSummary& character)
        {
            text(lua, "PlayerName", character.mName);
            text(lua, "ClassName", character.mClass);
            text(lua, "CellId", character.mCell);
            text(lua, "CellName", cellDisplayName(character.mCell));
            number(lua, "Level", character.mLevel);
            number(lua, "TimePlayed", character.mPlayed);
            if (character.mMaxHealth > 0)
            {
                number(lua, "Health", character.mHealth);
                number(lua, "MaximumHealth", character.mMaxHealth);
            }
        }

        void manifest(lua_State* lua, const std::vector<std::string>& files)
        {
            lua_newtable(lua);
            int index = 0;
            for (const auto& name : files)
            {
                pushString(lua, name);
                lua_rawseti(lua, -2, ++index);
            }
            lua_setreadonly(lua, -1, true);
            lua_setfield(lua, -2, "Files");
        }

        void slot(lua_State* lua, Network::WorldId world, const Network::CharacterSummary& character,
            const Network::Snapshot* snapshot, std::string_view gameId)
        {
            lua_newtable(lua);
            text(lua, "WorldId", world.toString());
            text(lua, "GameId", gameId);
            text(lua, "CharacterId", character.mId.toString());
            if (snapshot)
            {
                manifest(lua, snapshot->mFiles);
                text(lua, "Id", snapshot->mId.toString());
                text(lua, "Description", snapshot->mDescription);
                text(lua, "Kind", snapshot->mKind);
            }
            else
                text(lua, "Kind", "Current");
            if (character.mTime)
                text(lua, "TimestampText", Misc::timeTToString(character.mTime, "%Y.%m.%d %T"));
            lua_pushboolean(lua, character.mScreenshot);
            lua_setfield(lua, -2, "HasScreenshot");
            lua_newtable(lua);
            profile(lua, character);
            lua_setfield(lua, -2, "Metadata");
        }
    }

    WorldSaves& WorldSaves::self(lua_State* lua)
    {
        return *static_cast<WorldSaves*>(lua_touserdata(lua, lua_upvalueindex(1)));
    }

    std::string WorldSaves::displayName(const Network::WorldSummary& world)
    {
        if (!world.mHasCustomName && world.mCell.starts_with("Esm3ExteriorCell:"))
            return cellDisplayName(world.mCell) + " (" + world.mId.toString().substr(0, 8) + ")";
        return world.mName;
    }

    int WorldSaves::worlds(lua_State* lua)
    {
        auto& session = self(lua).mSession;
        lua_newtable(lua);
        int index = 0;
        for (const auto& world : session.worlds())
        {
            if (!world.mPrivate)
                continue;
            const auto current = session.assignment();
            const bool active = current && current->mWorld == world.mId;
            if (!active && !world.mStatus.empty() && world.mStatus != "ContentMismatch")
                continue;
            lua_newtable(lua);
            manifest(lua, world.mFiles);
            text(lua, "Id", world.mId.toString());
            text(lua, "GameId", session.gameId());
            text(lua, "Name", displayName(world));
            text(lua, "Status", world.mStatus);
            number(lua, "LastPlayed", double(world.mLastPlayed));
            if (world.mCreated)
                number(lua, "Created", double(world.mCreated));
            if (world.mLastPlayed)
                text(lua, "LastPlayedText", Misc::timeTToString(world.mLastPlayed, "%Y.%m.%d %T"));
            lua_rawseti(lua, -2, ++index);
        }
        return 1;
    }

    int WorldSaves::characters(lua_State* lua)
    {
        const auto id = uuid<Network::WorldId>(lua, 2);
        auto& session = self(lua).mSession;
        lua_newtable(lua);
        int index = 0;
        for (const auto& character : session.profiles(id))
        {
            lua_newtable(lua);
            text(lua, "Id", character.mId.toString());
            profile(lua, character);
            slot(lua, id, character, nullptr, session.gameId());
            lua_setfield(lua, -2, "Current");
            lua_rawseti(lua, -2, ++index);
        }
        return 1;
    }

    int WorldSaves::slots(lua_State* lua)
    {
        auto& session = self(lua).mSession;
        const auto world = uuid<Network::WorldId>(lua, 2);
        const auto character = uuid<Network::CharacterId>(lua, 3);
        lua_newtable(lua);
        int index = 0;
        for (const auto& entry :
            Network::snapshots(session.privateDirectory(world), world, session.account(), character, session.gameId()))
        {
            slot(lua, world, entry.mProfile, &entry, session.gameId());
            lua_rawseti(lua, -2, ++index);
        }
        return 1;
    }

    int WorldSaves::screenshot(lua_State* lua)
    {
        try
        {
            const auto bytes = self(lua).mSession.screenshot(request(lua));
            if (bytes.empty())
                return 0;
            auto texture = MyGUIPlatform::createTextureFromJpeg(bytes);
            if (!texture)
                return 0;
            const MyGUI::IntSize size{ texture->getWidth(), texture->getHeight() };
            pushUserdata(lua, imageResourceType, ImageResource{ std::move(texture), size, false });
            return 1;
        }
        catch (const std::exception& error)
        {
            Log(Debug::Warning) << "Save preview: " << error.what();
            return 0;
        }
    }

    int WorldSaves::play(lua_State* lua)
    {
        auto& saves = self(lua);
        auto& session = saves.mSession;
        if (saves.mLoad || saves.mSave || session.isConnecting()
            || (session.isConnected() && !session.isSinglePlayer()))
            return failed(lua, "SaveBusy");
        auto game = request(lua);
        try
        {
            // Validate the destination before leaving the running game.
            const auto profiles = session.profiles(game.mWorld);
            if (profiles.size() != 1 || profiles.front().mId != game.mCharacter)
                return failed(lua, "SaveNotFound");
            if (game.mSnapshot)
                Network::checkSnapshot(
                    *Network::readSave(Network::snapshotPath(session.privateDirectory(game.mWorld), *game.mSnapshot)),
                    game.mWorld, session.account(), game.mCharacter, session.gameId());
            if (session.isConnected())
            {
                saves.mLoad = std::move(game);
                MWBase::Environment::get().getStateManager()->requestReturnToTitle();
            }
            else
                session.play(std::move(game));
            lua_pushboolean(lua, true);
            return 1;
        }
        catch (const std::exception& error)
        {
            Log(Debug::Warning) << "Load world: " << error.what();
            return failed(lua, "SaveNotFound");
        }
    }

    bool WorldSaves::available() const
    {
        return mSession.isSinglePlayer() && mSession.isConnected() && !mLoad && !mSave
            && MWBase::Environment::get().getStateManager()->getState() == MWBase::StateManager::State_Running;
    }

    int WorldSaves::canSave(lua_State* lua)
    {
        lua_pushboolean(lua, self(lua).available());
        return 1;
    }

    int WorldSaves::isAutosaving(lua_State* lua)
    {
        const auto& save = self(lua).mSave;
        lua_pushboolean(lua, save && save->mKind == "Auto");
        return 1;
    }

    int WorldSaves::save(lua_State* lua)
    {
        auto& saves = self(lua);
        if (!saves.available())
            return failed(lua, "SaveGameDenied");
        const auto name = checkString(lua, 2);
        const auto kind = checkString(lua, 3);
        if (name.size() > 256 || name.find_first_not_of(" \t\r\n") == std::string_view::npos)
            return failed(lua, "EmptySaveNameError");
        if (kind == "Auto" && !Settings::saves().mAutosave)
            return failed(lua, "SaveGameDenied");
        const auto& screen = *static_cast<const std::shared_ptr<UiRuntime::Screen>*>(
            testUserdata(lua, lua_upvalueindex(2), screenType));
        auto& context = getBindingContext(*screen);
        if (context.mSaveResult)
            return failed(lua, "SaveBusy");
        std::optional<Network::SnapshotId> overwrite;
        if (!lua_isnoneornil(lua, 4))
            overwrite = uuid<Network::SnapshotId>(lua, 4);
        context.mSaveResult = std::make_shared<Result>(Result::Pending);
        saves.mSave = PendingSave{ std::string(name), std::string(kind), overwrite, context.mSaveResult };
        context.mSaveCompleted = std::make_shared<Signal>();
        lua_newtable(lua);
        pushUserdata(lua, signalType, SignalHandle{ screen, context.mSaveCompleted });
        lua_setfield(lua, -2, "Completed");
        return 1;
    }

    int WorldSaves::erase(lua_State* lua)
    {
        try
        {
            if (self(lua).mSession.deleteSnapshot(request(lua)))
            {
                lua_pushboolean(lua, true);
                return 1;
            }
        }
        catch (const std::exception& error)
        {
            Log(Debug::Warning) << "Delete snapshot: " << error.what();
        }
        return failed(lua, "SaveNotFound");
    }

    void WorldSaves::update(bool atTitle, SceneUtil::FrameLoop* replicaViewer)
    {
        if (mLoad && atTitle && !mSession.isConnected() && !mSession.isConnecting())
        {
            auto load = std::exchange(mLoad, {});
            try
            {
                mSession.play(std::move(*load));
            }
            catch (const std::exception& error)
            {
                Log(Debug::Error) << "Restart world: " << error.what();
            }
        }
        if (available() && mSession.takeAutosaveRequest() && Settings::saves().mAutosave)
        {
            const auto description = MWBase::Environment::get().getL10nManager()->getMessage("LuaV2Title", "AutoSnapshot");
            mSave = PendingSave{ description, "Auto", {}, std::make_shared<Result>(Result::Pending) };
        }
        if (!mSave)
            return;
        // Present one frame with the pending autosave visible before the synchronous checkpoint.
        if (mSave->mKind == "Auto" && !std::exchange(mSave->mAnnounced, true))
            return;
        auto save = std::exchange(mSave, {});
        try
        {
            if (!available())
            {
                *save->mResult = Result::Denied;
                return;
            }
            std::vector<char> jpeg;
            try
            {
                jpeg = replicaViewer ? MWRender::ScreenshotManager(replicaViewer).screenshot(512, 288)
                                     : MWBase::Environment::get().getWorld()->screenshot(518, 266);
            }
            catch (const std::exception& error)
            {
                Log(Debug::Warning) << "Save thumbnail unavailable: " << error.what();
            }
            const int limit = save->mKind == "Quick" ? Settings::saves().mMaxQuicksaves.get() : 1;
            mSession.saveSnapshot(save->mDescription, save->mKind, save->mOverwrite, jpeg, limit);
            if (!replicaViewer)
            {
                auto& windows = static_cast<MWGui::WindowManager&>(*MWBase::Environment::get().getWindowManager());
                windows.mapRenderer().saveAtlas();
            }
            *save->mResult = Result::Saved;
        }
        catch (const std::exception& error)
        {
            Log(Debug::Error) << "Save snapshot: " << error.what();
            *save->mResult = Result::WriteFailed;
        }
    }
}
