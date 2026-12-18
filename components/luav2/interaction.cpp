#include "interaction.hpp"

#include "call.hpp"
#include "commerce.hpp"
#include "worldbindings.hpp"

#include <cmath>
#include <components/debug/debuglog.hpp>
#include <luav2/activationrules.hpp>

namespace LuaV2
{
    using namespace LuaUtil::Binding;
    namespace
    {
        int getCurrent(lua_State* lua);
        bool evaluateInteractionRule(WorldBindings& view, const ObjectPtr& player, const ObjectPtr& target,
            std::string_view action);
        int getSpeech(lua_State* lua);
        int finishSpeech(lua_State* lua);
        int choose(lua_State* lua);
        int getResponses(lua_State* lua);
        std::optional<Interaction> runInteraction(
            WorldBindings& view, const ObjectPtr& actor, const ObjectPtr& target, int choice);
    }

    void registerInteractionService(Runtime& runtime, WorldBindings& view)
    {
        runtime.registerService(Role::Client, "InteractionService", [&](lua_State* lua) {
            lua_pushlightuserdata(lua, &view);
            setFunction<getCurrent>(lua, "GetCurrent", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<choose>(lua, "Choose", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<getSpeech>(lua, "GetSpeech", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<finishSpeech>(lua, "FinishSpeech", 1);
        });

        runtime.registerService(Role::Server, "InteractionService", [&](lua_State* lua) {
            const int service = lua_gettop(lua);
            loadText(lua, sTes3Dialogue, "morrowind/dialogue.lua");
            lua_pushlightuserdata(lua, &view);
            pushFunction<getResponses>(lua, 1);
            pushCommerce(lua, view);
            view.mCrime.push(lua);
            call(lua, 3, 5);
            view.mInteractionRule = RegistryRef(lua, -1);
            lua_pop(lua, 1);
            lua_setfield(lua, service, "RegisterActivationRule");
            view.world().mInteractionRule = [&view](const ObjectPtr& player, const ObjectPtr& target, std::string_view action) {
                return evaluateInteractionRule(view, player, target, action);
            };
            view.mRegisterDialogue = RegistryRef(lua, -1);
            lua_pop(lua, 1);
            view.mInteract = RegistryRef(lua, -1);
            lua_pop(lua, 1);
            lua_setfield(lua, service, "RegisterHandler");
            view.world().mInteract = [&view](const ObjectPtr& actor, const ObjectPtr& target, int choice) {
                return runInteraction(view, actor, target, choice);
            };
        });
    }

    namespace
    {
        WorldBindings& bindings(lua_State* lua)
        {
            return *static_cast<WorldBindings*>(lua_touserdata(lua, lua_upvalueindex(1)));
        }

        int pushPage(lua_State* lua, WorldBindings& view, const ObjectPtr& player)
        {
            if (!player || !player->mState.mInteraction)
            {
                lua_pushnil(lua);
                return 1;
            }
            const auto& page = *player->mState.mInteraction;
            lua_newtable(lua);
            view.push(lua, view.world().find(page.mTarget));
            lua_setfield(lua, -2, "Target");
            if (page.mTarget.starts_with("mwscript:"))
            {
                pushString(lua, page.mTarget.substr(9));
                lua_setfield(lua, -2, "Prompt");
            }
            if (!page.mSpeaker.empty())
            {
                const auto speaker = view.world().find(page.mSpeaker);
                if (speaker && isA(speaker->mState.mKind, "Actor"))
                    view.push(lua, speaker);
                else
                    lua_pushnil(lua);
                lua_setfield(lua, -2, "Speaker");
            }
            pushString(lua, page.mText);
            lua_setfield(lua, -2, "Text");
            lua_pushnumber(lua, page.mRevision);
            lua_setfield(lua, -2, "Revision");
            lua_newtable(lua);
            int index = 0;
            for (const auto& option : page.mOptions)
            {
                pushString(lua, option);
                lua_rawseti(lua, -2, ++index);
            }
            lua_setreadonly(lua, -1, true);
            lua_setfield(lua, -2, "Options");
            lua_setreadonly(lua, -1, true);
            return 1;
        }

        int pushSpeech(lua_State* lua, WorldBindings& view, const ObjectPtr& player)
        {
            if (!player || !player->mState.mSpeech)
            {
                lua_pushnil(lua);
                return 1;
            }
            const auto& line = *player->mState.mSpeech;
            lua_newtable(lua);
            const auto speaker = view.world().find(line.mSpeaker);
            if (speaker && isA(speaker->mState.mKind, "Actor"))
            {
                view.push(lua, speaker);
                lua_setfield(lua, -2, "Speaker");
            }
            pushString(lua, line.mFile);
            lua_setfield(lua, -2, "File");
            pushString(lua, line.mText);
            lua_setfield(lua, -2, "Text");
            lua_pushnumber(lua, line.mRevision);
            lua_setfield(lua, -2, "Revision");
            lua_setreadonly(lua, -1, true);
            return 1;
        }

        int getCurrent(lua_State* lua)
        {
            auto& view = bindings(lua);
            return pushPage(lua, view, view.world().find(view.mLocalPlayer));
        }

        int getSpeech(lua_State* lua)
        {
            auto& view = bindings(lua);
            return pushSpeech(lua, view, view.world().find(view.mLocalPlayer));
        }

        bool evaluateInteractionRule(WorldBindings& view, const ObjectPtr& player, const ObjectPtr& target,
            std::string_view action)
        {
            WorldEvaluation guard(view.world());
            bool allowed = false;
            try
            {
                runProtected(view.mInteractionRule.state(), [&](lua_State* lua) {
                    view.mInteractionRule.push(lua);
                    view.push(lua, player);
                    view.push(lua, target);
                    pushString(lua, action);
                    pushPage(lua, view, player);
                    pushSpeech(lua, view, player);
                    call(lua, 5, 1);
                    allowed = checkBoolean(lua, -1);
                });
            }
            catch (const std::exception& error)
            {
                Log(Debug::Error) << "Interaction rule rejected activation: " << error.what();
            }
            return allowed;
        }

        int finishSpeech(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto player = view.world().find(view.mLocalPlayer);
            const double revision = checkNumber(lua, 2);
            if (player && player->mState.mSpeech && player->mState.mSpeech->mRevision == revision)
                view.world().mFinishedSpeech = player->mState.mSpeech->mRevision;
            return 0;
        }

        int choose(lua_State* lua)
        {
            auto& view = bindings(lua);
            auto& world = view.world();
            const auto player = world.find(view.mLocalPlayer);
            const double revision = checkNumber(lua, 2);
            const double index = checkNumber(lua, 3);
            const auto* page = player && player->mState.mInteraction ? &*player->mState.mInteraction : nullptr;
            const bool valid = !world.mChoice && page && page->mRevision == revision && index >= 0
                && index <= page->mOptions.size() && std::floor(index) == index;
            if (valid)
            {
                InteractionChoice choice{ page->mRevision, static_cast<std::uint8_t>(index) };
                if (lua_istable(lua, 4))
                {
                    const int count = lua_objlen(lua, 4);
                    if (count > static_cast<int>(InteractionChoice::MaxFields))
                        throw std::invalid_argument("Too many interaction fields");
                    for (int i = 1; i <= count; ++i)
                    {
                        lua_rawgeti(lua, 4, i);
                        const auto field = checkString(lua, -1);
                        if (field.size() > InteractionChoice::MaxFieldBytes)
                            throw std::invalid_argument("Interaction field exceeds 512 bytes");
                        choice.mFields.emplace_back(field);
                        lua_pop(lua, 1);
                    }
                }
                else if (!lua_isnoneornil(lua, 4))
                {
                    choice.mText = checkString(lua, 4);
                    if (choice.mText.size() > 64)
                        throw std::invalid_argument("Interaction response exceeds 64 bytes");
                }
                world.mChoice = std::move(choice);
            }
            lua_pushboolean(lua, valid);
            return 1;
        }

        int getResponses(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto target = checkObject(lua, 1, view);
            const auto actor = checkObject(lua, 3, view);
            const auto topicName = lua_isnoneornil(lua, 4) ? std::nullopt : std::optional(checkString(lua, 4));
            auto state = target->mState;
            if (state.mMorrowind)
                state.mMorrowind->mBaseDisposition = static_cast<int>(checkNumber(lua, 2));
            lua_newtable(lua);
            if (view.world().mResponses)
                for (const auto& [topic, text] : view.world().mResponses(actor, state, topicName))
                {
                    pushString(lua, text);
                    lua_setfield(lua, -2, topic.c_str());
                }
            return 1;
        }

        std::optional<Interaction> runInteraction(
            WorldBindings& view, const ObjectPtr& actor, const ObjectPtr& target, int choice)
        {
            std::optional<Interaction> result;
            try
            {
                runProtected(view.mInteract.state(), [&](lua_State* lua) {
                    view.mInteract.push(lua);
                    view.push(lua, actor);
                    view.push(lua, target);
                    lua_pushinteger(lua, choice);
                    call(lua, 3, 2);
                    if (lua_isnil(lua, -2))
                        return;
                    auto& page = result.emplace();
                    page.mText = checkString(lua, -2);
                    if (page.mText.size() > 2048 || !lua_istable(lua, -1) || lua_objlen(lua, -1) > 64)
                        throw std::runtime_error("Invalid interaction page");
                    const int count = lua_objlen(lua, -1);
                    for (int i = 1; i <= count; ++i)
                    {
                        lua_rawgeti(lua, -1, i);
                        if (page.mOptions.emplace_back(checkString(lua, -1)).size() > 256)
                            throw std::runtime_error("Interaction option too long");
                        lua_pop(lua, 1);
                    }
                });
                return result;
            }
            catch (const std::exception& error)
            {
                Log(Debug::Error) << "SERVER interaction failed: " << error.what();
                return {};
            }
        }
    }
}
