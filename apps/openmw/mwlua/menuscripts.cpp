#include "menuscripts.hpp"

#include "nativefunction.hpp"
#include <components/misc/strings/lower.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/statemanager.hpp"
#include "../mwstate/character.hpp"

#include "context.hpp"
#include "luamanagerimp.hpp"

namespace MWLua
{
    namespace
    {
        const MWState::Character* findCharacter(std::string_view characterDir)
        {
            MWBase::StateManager* manager = MWBase::Environment::get().getStateManager();
            for (auto it = manager->characterBegin(); it != manager->characterEnd(); ++it)
                if (it->getPath().filename() == characterDir)
                    return &*it;
            return nullptr;
        }

        const MWState::Slot* findSlot(const MWState::Character* character, std::string_view slotName)
        {
            if (!character)
                return nullptr;
            for (const MWState::Slot& slot : *character)
                if (slot.mPath.filename() == slotName)
                    return &slot;
            return nullptr;
        }

        bool shouldBypass(const std::optional<Native::Table>& options)
        {
            if (options.has_value())
                return options->get_or("bypass", false);

            return false;
        }
        void pushSaves(lua_State* state, const MWState::Character& character)
        {
            using namespace LuaUtil::Binding;
            lua_newtable(state);
            for (const MWState::Slot& slot : character)
            {
                pushString(state, slot.mPath.filename().string());
                lua_createtable(state, 0, 6);
                const auto set = [state](const char* key, const auto& value) {
                    Native::push(state, value);
                    lua_setfield(state, -2, key);
                };
                set("description", slot.mProfile.mDescription);
                set("playerName", slot.mProfile.mPlayerName);
                set("playerLevel", slot.mProfile.mPlayerLevel);
                set("timePlayed", slot.mProfile.mTimePlayed);
                const auto systemTime = std::chrono::system_clock::now()
                    - (std::filesystem::file_time_type::clock::now() - slot.mTimeStamp);
                set("creationTime", std::chrono::duration<double>(systemTime.time_since_epoch()).count());

                const auto& files = slot.mProfile.mContentFiles;
                lua_createtable(state, static_cast<int>(files.size()), 0);
                int index = 1;
                for (const auto& file : files)
                {
                    pushString(state, Misc::StringUtils::lowerCase(file));
                    lua_rawseti(state, -2, index++);
                }
                lua_setfield(state, -2, "contentFiles");
                lua_rawset(state, -3);
            }
        }
    }

    void pushMenuPackage(const Context& context)
    {
        lua_State* lua = context.mLua->unsafeState();
        lua_newtable(lua);

        Native::constants(lua, "STATE",
            {
                { "NoGame", static_cast<int>(MWBase::StateManager::State_NoGame) },
                { "Running", static_cast<int>(MWBase::StateManager::State_Running) },
                { "Ended", static_cast<int>(MWBase::StateManager::State_Ended) },
            });

        Native::bind(lua, "getState", []() -> int { return MWBase::Environment::get().getStateManager()->getState(); });

        Native::bind(lua, "newGame", [](const std::optional<Native::Table>& options) {
            MWBase::Environment::get().getStateManager()->requestNewGame(shouldBypass(options));
        });

        Native::bind(lua, "loadGame", [](std::string_view dir, std::string_view slotName) {
            const MWState::Character* character = findCharacter(dir);
            const MWState::Slot* slot = findSlot(character, slotName);
            if (!slot)
                throw std::runtime_error("Save game slot not found: " + std::string(dir) + "/" + std::string(slotName));
            MWBase::Environment::get().getStateManager()->requestLoad(character, slot->mPath);
        });

        Native::bind(lua, "deleteGame", [](std::string_view dir, std::string_view slotName) {
            const MWState::Character* character = findCharacter(dir);
            const MWState::Slot* slot = findSlot(character, slotName);
            if (!slot)
                throw std::runtime_error("Save game slot not found: " + std::string(dir) + "/" + std::string(slotName));
            MWBase::Environment::get().getStateManager()->deleteGame(character, slot);
        });

        Native::bind(lua, "getCurrentSaveDir", []() -> std::optional<std::string> {
            MWBase::StateManager* manager = MWBase::Environment::get().getStateManager();
            const MWState::Character* character = manager->getCurrentCharacter();
            if (character)
                return character->getPath().filename().string();
            else
                return std::nullopt;
        });

        Native::bind(
            lua, "saveGame", [context](std::string_view description, std::optional<std::string_view> slotName) {
                if (!context.mLuaManager->isSynchronizedUpdateRunning())
                    throw std::runtime_error(
                        "menu.saveGame can only be used during engine or event handler processing");
                MWBase::StateManager* manager = MWBase::Environment::get().getStateManager();
                if (manager->getState() != MWBase::StateManager::State_Running)
                    throw std::runtime_error("menu.saveGame can only be used in a running game");
                const MWState::Character* character = manager->getCurrentCharacter();
                const MWState::Slot* slot = nullptr;
                if (slotName)
                    slot = findSlot(character, *slotName);
                manager->saveGame(description, slot);
            });

        LuaUtil::Binding::setFunction<+[](lua_State* state) -> int {
            using namespace LuaUtil::Binding;
            const auto dir = checkString(state, 1);
            const auto* character = findCharacter(dir);
            if (!character)
                throw std::runtime_error("Saves not found: " + std::string(dir));
            pushSaves(state, *character);
            return 1;
        }>(lua, "getSaves");
        LuaUtil::Binding::setFunction<+[](lua_State* state) -> int {
            using namespace LuaUtil::Binding;
            lua_newtable(state);
            auto& manager = *MWBase::Environment::get().getStateManager();
            for (auto it = manager.characterBegin(); it != manager.characterEnd(); ++it)
            {
                pushString(state, it->getPath().filename().string());
                pushSaves(state, *it);
                lua_rawset(state, -3);
            }
            return 1;
        }>(lua, "getAllSaves");
        Native::bind(lua, "quit", []() { MWBase::Environment::get().getStateManager()->requestQuit(); });
        LuaUtil::wrapReadOnly(lua);
    }
}
