#include "saveservice.hpp"

#include "../../bindingcontext.hpp"
#include "../../datatypes/imageresource.hpp"

#include <cmath>
#include <filesystem>
#include <utility>

#include <MyGUI_LanguageManager.h>

#include <components/debug/debuglog.hpp>
#include <components/esm3/loadclas.hpp>
#include <components/files/conversion.hpp>
#include <components/misc/strings/algorithm.hpp>
#include <components/misc/timeconvert.hpp>
#include <components/myguiplatform/myguitexture.hpp>
#include <components/settings/values.hpp>

#include "../../../mwbase/environment.hpp"
#include "../../../mwbase/statemanager.hpp"
#include "../../../mwbase/world.hpp"
#include "../../../mwstate/character.hpp"
#include "../../../mwworld/datetimemanager.hpp"
#include "../../../mwworld/esmstore.hpp"
#include "../../../mwworld/timestamp.hpp"

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    namespace
    {
        constexpr char characterType[] = "LuaV2.SaveCharacter";
        constexpr char saveType[] = "LuaV2.SaveSlot";

        struct CharacterHandle
        {
            std::filesystem::path mPath;
            bool operator==(const CharacterHandle&) const = default;
        };

        struct SaveHandle
        {
            CharacterHandle mCharacter;
            std::filesystem::path mPath;
            std::filesystem::file_time_type mModified;
            bool operator==(const SaveHandle&) const = default;
        };

        template <class Handle>
        void registerHandle(lua_State* lua, const char* type);

        int getCurrentCharacter(lua_State* state);
        int getLastSave(lua_State* state);
        int canSave(lua_State* state);
        int getSuggestedName(lua_State* state);
        int createSave(lua_State* state);
        int overwriteSave(lua_State* state);
        int getCharacters(lua_State* state);
        int getSaves(lua_State* state);
        int getScreenshot(lua_State* state);
        int loadSave(lua_State* state);
        int deleteSave(lua_State* state);
    }

    void registerSaveBindings(lua_State* lua)
    {
        registerHandle<CharacterHandle>(lua, characterType);
        registerHandle<SaveHandle>(lua, saveType);
    }

    void registerSaveService(lua_State* lua, const std::shared_ptr<UiRuntime::Screen>& screen)
    {
        lua_newtable(lua);
        setFunction<getCurrentCharacter>(lua, "GetCurrentCharacter");
        setFunction<getLastSave>(lua, "GetLastSave");
        setFunction<canSave>(lua, "CanSave");
        setFunction<getSuggestedName>(lua, "GetSuggestedName");
        pushUserdata(lua, screenType, screen);
        setFunction<createSave>(lua, "CreateSave", 1);
        pushUserdata(lua, screenType, screen);
        setFunction<overwriteSave>(lua, "OverwriteSave", 1);
        setFunction<getCharacters>(lua, "GetCharacters");
        setFunction<getSaves>(lua, "GetSaves");
        setFunction<getScreenshot>(lua, "GetScreenshot");
        setFunction<loadSave>(lua, "Load");
        setFunction<deleteSave>(lua, "Delete");
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "SaveService");
    }

    namespace
    {
        MWBase::StateManager& game()
        {
            return *MWBase::Environment::get().getStateManager();
        }

        const MWState::Character* findCharacter(const CharacterHandle& id)
        {
            auto& manager = game();
            for (auto it = manager.characterBegin(); it != manager.characterEnd(); ++it)
                if (it->getPath() == id.mPath && it->begin() != it->end())
                    return &*it;
            return nullptr;
        }

        const MWState::Slot* findSlot(const MWState::Character* character, const SaveHandle& id)
        {
            if (character)
                for (const auto& slot : *character)
                    if (slot.mPath == id.mPath && slot.mTimeStamp == id.mModified)
                        return &slot;
            return nullptr;
        }

        void setText(lua_State* lua, const char* key, std::string_view value)
        {
            pushString(lua, value);
            lua_setfield(lua, -2, key);
        }

        void setNumber(lua_State* lua, const char* key, double value)
        {
            lua_pushnumber(lua, value);
            lua_setfield(lua, -2, key);
        }

        void addPlayerDetails(lua_State* lua, const ESM::SavedGame& profile)
        {
            setText(lua, "PlayerName", profile.mPlayerName);
            setNumber(lua, "Level", profile.mPlayerLevel);
            if (profile.mPlayerClassId.empty())
                setText(lua, "ClassName", profile.mPlayerClassName);
            else if (const auto* record
                = MWBase::Environment::get().getESMStore()->get<ESM::Class>().search(profile.mPlayerClassId))
                setText(lua, "ClassName", record->mName);
        }

        void pushSave(lua_State* lua, const CharacterHandle& character, const MWState::Slot& slot)
        {
            const auto& profile = slot.mProfile;
            lua_newtable(lua);
            pushUserdata(lua, saveType, SaveHandle{ character, slot.mPath, slot.mTimeStamp });
            lua_setfield(lua, -2, "Handle");
            setText(lua, "Description", profile.mDescription);
            const auto timestamp = Misc::toTimeT(slot.mTimeStamp);
            setNumber(lua, "Timestamp", static_cast<double>(timestamp));
            try
            {
                setText(lua, "TimestampText", Misc::timeTToString(timestamp, "%Y.%m.%d %T"));
            }
            catch (const std::system_error&)
            {
                // Some file dates cannot be converted to a local calendar date.
            }
            lua_pushboolean(lua, !profile.mScreenshot.empty());
            lua_setfield(lua, -2, "HasScreenshot");

            lua_newtable(lua);
            addPlayerDetails(lua, profile);
            if (std::isfinite(profile.mTimePlayed) && profile.mTimePlayed >= 0)
                setNumber(lua, "TimePlayed", profile.mTimePlayed);
            if (!profile.mPlayerCellName.empty())
                setText(lua, "CellName",
                    MyGUI::LanguageManager::getInstance()
                        .replaceTags(std::format("#{{sCell={}}}", profile.mPlayerCellName))
                        .asUTF8());
            if (profile.mCurrentDay > 0)
                setNumber(lua, "CurrentDay", profile.mCurrentDay);
            if (profile.mMaximumHealth > 0 && std::isfinite(profile.mMaximumHealth)
                && std::isfinite(profile.mCurrentHealth))
            {
                setNumber(lua, "Health", profile.mCurrentHealth);
                setNumber(lua, "MaximumHealth", profile.mMaximumHealth);
            }
            const auto& date = profile.mInGameTime;
            if (date.mDay > 0 && date.mMonth >= 0 && date.mMonth < 12 && date.mGameHour >= 0 && date.mGameHour < 24)
            {
                const auto& time = *MWBase::Environment::get().getWorld()->getTimeManager();
                setText(lua, "InGameDate",
                    std::format(
                        "{} {} {}", date.mDay, time.getMonthName(date.mMonth), time.formatTimeOfDay(date.mGameHour)));
            }
            lua_setreadonly(lua, -1, true);
            lua_setfield(lua, -2, "Metadata");
            lua_setreadonly(lua, -1, true);
        }

        int failure(lua_State* lua, std::string_view reason)
        {
            lua_pushboolean(lua, false);
            pushString(lua, reason);
            return 2;
        }

        int queueSave(lua_State* lua, std::string_view description, const MWState::Slot* slot)
        {
            if (description.find_first_not_of(" \t\n\r\f\v") == std::string_view::npos)
                return failure(lua, "EmptySaveNameError");
            if (!game().canSave())
                return failure(lua, "SaveGameDenied");
            const auto& screen = handle<std::shared_ptr<UiRuntime::Screen>>(lua, lua_upvalueindex(1), screenType);
            auto& context = getBindingContext(*screen);
            if (context.mSaveResult)
                return failure(lua, "SaveBusy");
            auto result = game().requestSave(std::string(description), slot);
            if (!result)
                return failure(lua, "SaveBusy");
            context.mSaveResult = std::move(result);
            context.mSaveCompleted = std::make_shared<Signal>();
            lua_newtable(lua);
            pushUserdata(lua, signalType, SignalHandle{ screen, context.mSaveCompleted });
            lua_setfield(lua, -2, "Completed");
            lua_setreadonly(lua, -1, true);
            return 1;
        }

        template <class Handle>
        int equalHandles(lua_State* state)
        {
            const auto name = checkString(state, lua_upvalueindex(1));
            const auto* left = static_cast<const Handle*>(testUserdata(state, 1, name.data()));
            const auto* right = static_cast<const Handle*>(testUserdata(state, 2, name.data()));
            lua_pushboolean(state, left && right && *left == *right);
            return 1;
        }

        template <class Handle>
        void registerHandle(lua_State* lua, const char* type)
        {
            beginMetatable(lua, type);
            pushString(lua, type);
            setFunction<equalHandles<Handle>>(lua, "__eq", 1);
            lua_setreadonly(lua, -1, true);
            lua_pop(lua, 1);
        }
    }

    void dispatchSaveCompletion(lua_State* lua, BindingContext& context)
    {
        using Result = MWBase::StateManager::SaveResult;
        if (!context.mSaveResult || *context.mSaveResult == Result::Pending)
            return;
        const auto result = *std::exchange(context.mSaveResult, {});
        auto signal = std::exchange(context.mSaveCompleted, {});
        std::string message;
        switch (result)
        {
            case Result::Saved:
                message = "Saved";
                break;
            case Result::Denied:
                message = "SaveGameDenied";
                break;
            case Result::SlotMissing:
                message = "SaveNotFound";
                break;
            default:
                message = "SaveWriteFailed";
                break;
        }
        signal->emit(lua, message);
        signal->close();
    }

    namespace
    {
        int getCurrentCharacter(lua_State* state)
        {
            if (const auto* character = game().getCurrentCharacter())
                pushUserdata(state, characterType, CharacterHandle{ character->getPath() });
            else
                lua_pushnil(state);
            return 1;
        }

        int getLastSave(lua_State* state)
        {
            if (const auto* slot = game().getLastSave())
                pushSave(state, CharacterHandle{ game().getCurrentCharacter()->getPath() }, *slot);
            else
                lua_pushnil(state);
            return 1;
        }

        int canSave(lua_State* state)
        {
            lua_pushboolean(state, game().canSave());
            return 1;
        }

        int getSuggestedName(lua_State* state)
        {
            if (!Settings::gui().mControllerMenus || !game().canSave())
                lua_pushnil(state);
            else
            {
                const auto& time = *MWBase::Environment::get().getWorld()->getTimeManager();
                const auto timestamp = time.getTimeStamp();
                const auto date = time.getEpochTimeStamp();
                const auto name = std::format("#{{Calendar:day}} {} - {} {} {}", timestamp.getDay(), date.mDay,
                    time.getMonthName(), time.formatTimeOfDay(timestamp.getHour()));
                pushString(state, MyGUI::LanguageManager::getInstance().replaceTags(name).asUTF8());
            }
            return 1;
        }

        int createSave(lua_State* state)
        {
            return queueSave(state, checkString(state, 2), nullptr);
        }

        int overwriteSave(lua_State* state)
        {
            const auto& id = handle<SaveHandle>(state, 2, saveType);
            const auto* character = findCharacter(id.mCharacter);
            const auto* slot = character == game().getCurrentCharacter() ? findSlot(character, id) : nullptr;
            if (!slot)
                return failure(state, "SaveNotFound");
            return queueSave(state, checkString(state, 3), slot);
        }

        int getCharacters(lua_State* state)
        {
            auto& manager = game();
            const auto* current = manager.getCurrentCharacter();
            const std::string& last = Settings::saves().mCharacter;
            const MWState::Character* preferred = nullptr;
            lua_newtable(state);
            int index = 0;
            for (auto it = manager.characterBegin(); it != manager.characterEnd(); ++it)
            {
                if (it->begin() == it->end())
                    continue;
                lua_newtable(state);
                pushUserdata(state, characterType, CharacterHandle{ it->getPath() });
                lua_setfield(state, -2, "Handle");
                addPlayerDetails(state, it->getSignature());
                lua_setreadonly(state, -1, true);
                lua_rawseti(state, -2, ++index);
                if (&*it == current
                    || (!current
                        && Misc::StringUtils::ciEqual(last, Files::pathToUnicodeString(it->getPath().filename()))))
                    preferred = &*it;
            }
            lua_setreadonly(state, -1, true);
            if (preferred)
                pushUserdata(state, characterType, CharacterHandle{ preferred->getPath() });
            else
                lua_pushnil(state);
            return 2;
        }

        int getSaves(lua_State* state)
        {
            const auto& id = handle<CharacterHandle>(state, 2, characterType);
            lua_newtable(state);
            if (const auto* character = findCharacter(id))
            {
                int index = 0;
                for (const auto& slot : *character)
                {
                    pushSave(state, id, slot);
                    lua_rawseti(state, -2, ++index);
                }
            }
            lua_setreadonly(state, -1, true);
            return 1;
        }

        int getScreenshot(lua_State* state)
        {
            const auto& id = handle<SaveHandle>(state, 2, saveType);
            const auto* slot = findSlot(findCharacter(id.mCharacter), id);
            if (slot && !slot->mProfile.mScreenshot.empty())
            {
                try
                {
                    auto texture = MyGUIPlatform::createTextureFromJpeg(slot->mProfile.mScreenshot);
                    if (texture && texture->getWidth() > 0 && texture->getHeight() > 0)
                    {
                        const MyGUI::IntSize size{ texture->getWidth(), texture->getHeight() };
                        pushUserdata(state, imageResourceType, ImageResource{ std::move(texture), size, true });
                        return 1;
                    }
                }
                catch (const std::exception& e)
                {
                    Log(Debug::Warning) << "Could not display saved game screenshot: " << e.what();
                }
            }
            lua_pushnil(state);
            return 1;
        }

        int loadSave(lua_State* state)
        {
            const auto& id = handle<SaveHandle>(state, 2, saveType);
            const auto* character = findCharacter(id.mCharacter);
            const auto* slot = findSlot(character, id);
            if (!slot)
                return failure(state, "SaveNotFound");
            game().requestLoad(character, slot->mPath);
            lua_pushboolean(state, true);
            return 1;
        }

        int deleteSave(lua_State* state)
        {
            const auto& id = handle<SaveHandle>(state, 2, saveType);
            const auto* character = findCharacter(id.mCharacter);
            const auto* slot = findSlot(character, id);
            if (!slot)
                return failure(state, "SaveNotFound");
            try
            {
                game().deleteGame(character, slot);
            }
            catch (const std::exception& e)
            {
                Log(Debug::Error) << "Could not delete saved game: " << e.what();
                return failure(state, "SaveDeleteFailed");
            }
            lua_pushboolean(state, true);
            return 1;
        }
    }
}
