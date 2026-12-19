#include "mwscriptbindings.hpp"

#include "nativefunction.hpp"
#include "recordvalue.hpp"

#include <components/compiler/locals.hpp>
#include <components/esm3/loaddial.hpp>
#include <components/lua/luastate.hpp>
#include <components/lua/util.hpp>
#include <components/misc/strings/lower.hpp>

#include "../mwbase/dialoguemanager.hpp"
#include "../mwbase/environment.hpp"
#include "../mwbase/scriptmanager.hpp"
#include "../mwbase/world.hpp"
#include "../mwscript/globalscripts.hpp"
#include "../mwscript/interpretercontext.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/worldimp.hpp"

#include "context.hpp"
#include "luamanagerimp.hpp"
#include "object.hpp"

#include <stdexcept>

namespace MWLua
{
    namespace
    {
        bool setLocalScriptEnabled(
            const Context& context, const GObject& obj, std::optional<GObject> player, bool enabled)
        {
            if (player.has_value() && player->ptr() != MWBase::Environment::get().getWorld()->getPlayerPtr())
                throw std::runtime_error("Second argument must either be a player or be missing");
            const MWWorld::Ptr& ptr = obj.ptr();
            const ESM::RefId scriptId = ptr.getClass().getScript(ptr);
            if (scriptId.empty() || !MWBase::Environment::get().getESMStore()->get<ESM::Script>().search(scriptId))
                return false;
            context.mLuaManager->addAction([obj, enabled] { obj.ptr().getRefData().setLocalScriptEnabled(enabled); },
                enabled ? "resumeLocalScript" : "pauseLocalScript");
            return true;
        }
    }

    struct MWScriptRef
    {
        ESM::RefId mId;
        std::optional<GObject> mObj;

        MWScript::Locals& getLocals()
        {
            if (mObj)
                return mObj->ptr().getRefData().getLocals();
            else
                return MWBase::Environment::get().getScriptManager()->getGlobalScripts().getLocals(mId);
        }
        bool isRunning() const
        {
            if (mObj.has_value()) // local script
            {
                MWWorld::LocalScripts& localScripts = MWBase::Environment::get().getWorld()->getLocalScripts();
                return localScripts.isRunning(mId, mObj->ptr());
            }

            return MWBase::Environment::get().getScriptManager()->getGlobalScripts().isRunning(mId);
        }
    };
    struct MWScriptVariables
    {
        MWScriptRef mRef;
    };
}

namespace MWLua
{

    float getGlobalVariableValue(const std::string_view globalId)
    {
        char varType = MWBase::Environment::get().getWorld()->getGlobalVariableType(globalId);
        if (varType == 'f')
        {
            return MWBase::Environment::get().getWorld()->getGlobalFloat(globalId);
        }
        else if (varType == 's' || varType == 'l')
        {
            return static_cast<float>(MWBase::Environment::get().getWorld()->getGlobalInt(globalId));
        }
        return 0;
    }

    void setGlobalVariableValue(const std::string_view globalId, float value)
    {
        const std::string name = Misc::StringUtils::lowerCase(globalId);
        char varType = MWBase::Environment::get().getWorld()->getGlobalVariableType(name);
        if (varType == 'f')
        {
            MWBase::Environment::get().getWorld()->setGlobalFloat(name, value);
        }
        else if (varType == 's' || varType == 'l')
        {
            MWBase::Environment::get().getWorld()->setGlobalInt(name, static_cast<int>(value));
        }
    }

    namespace
    {
        using namespace LuaUtil::Binding;
        using GlobalStore = MWWorld::Store<ESM::Global>;
        constexpr char scriptType[] = "Numidium.MWScript";
        constexpr char variablesType[] = "Numidium.MWScript.Variables";
        constexpr char globalsType[] = "Numidium.MWScript.Globals";

        template <class T>
        T& readUserdata(lua_State* lua, int index, const char* type)
        {
            return *static_cast<T*>(luaL_checkudata(lua, index, type));
        }

        template <class Fn>
        bool visitVariable(MWScript::Locals& locals, size_t index, const Fn& fn)
        {
            if (index < locals.mShorts.size())
            {
                fn('s', index, locals.mShorts[index]);
                return true;
            }
            index -= locals.mShorts.size();
            if (index < locals.mLongs.size())
            {
                fn('l', index, locals.mLongs[index]);
                return true;
            }
            index -= locals.mLongs.size();
            if (index < locals.mFloats.size())
            {
                fn('f', index, locals.mFloats[index]);
                return true;
            }
            return false;
        }

        const GlobalStore& globalStore()
        {
            return MWBase::Environment::get().getWorld()->getStore().get<ESM::Global>();
        }

        const ESM::Global* findGlobal(lua_State* lua)
        {
            const auto& store = globalStore();
            if (lua_type(lua, 2) == LUA_TSTRING)
                return store.search(ESM::RefId::deserializeText(checkString(lua, 2)));
            const auto index = collectionIndex(lua, 2, store.getSize());
            return index ? store.at(*index) : nullptr;
        }

        void registerTypes(lua_State* lua)
        {
            if (luaL_newmetatable(lua, scriptType))
            {
                setFunction<+[](lua_State* state) -> int {
                    const auto& script = readUserdata<MWScriptRef>(state, 1, scriptType);
                    pushString(state, "MWScript{" + script.mId.toDebugString() + "}");
                    return 1;
                }>(lua, "__tostring");
                setFunction<+[](lua_State* state) -> int {
                    const auto& script = readUserdata<MWScriptRef>(state, 1, scriptType);
                    const auto key = checkString(state, 2);
                    if (key == "isRunning")
                        lua_pushboolean(state, script.isRunning());
                    else if (key == "recordId")
                        pushString(state, script.mId.serializeText());
                    else if (key == "variables")
                        pushUserdata(state, variablesType, MWScriptVariables{ script });
                    else if (key == "object")
                    {
                        if (script.mObj)
                            return pushCachedObject(state, *script.mObj);
                        const auto* instance
                            = MWBase::Environment::get().getScriptManager()->getGlobalScripts().getScriptIfPresent(
                                script.mId);
                        if (!instance)
                            throw std::runtime_error("Invalid MWScriptRef");
                        const auto* ptr = instance->getPtrIfPresent();
                        if (ptr && !ptr->isEmpty())
                            return pushCachedObject(state, GObject(*ptr));
                        lua_pushnil(state);
                    }
                    else if (key == "player")
                        return pushCachedObject(state, GObject(MWBase::Environment::get().getWorld()->getPlayerPtr()));
                    else
                        lua_pushnil(state);
                    return 1;
                }>(lua, "__index");
            }
            lua_pop(lua, 1);

            if (luaL_newmetatable(lua, variablesType))
            {
                setFunction<+[](lua_State* state) -> int {
                    auto& script = readUserdata<MWScriptVariables>(state, 1, variablesType).mRef;
                    lua_pushnumber(state, static_cast<lua_Number>(script.getLocals().getSize(script.mId)));
                    return 1;
                }>(lua, "__len");
                setFunction<+[](lua_State* state) -> int {
                    auto& script = readUserdata<MWScriptVariables>(state, 1, variablesType).mRef;
                    auto& locals = script.getLocals();
                    if (lua_type(state, 2) == LUA_TSTRING)
                    {
                        const auto name = Misc::StringUtils::lowerCase(checkString(state, 2));
                        if (locals.hasVar(script.mId, name))
                        {
                            lua_pushnumber(state, locals.getVarAsDouble(script.mId, name));
                            return 1;
                        }
                    }
                    else if (const auto index = collectionIndex(state, 2, locals.getSize(script.mId)))
                    {
                        if (visitVariable(
                                locals, *index, [state](char, size_t, auto value) { lua_pushnumber(state, value); }))
                            return 1;
                    }
                    lua_pushnil(state);
                    return 1;
                }>(lua, "__index");
                setFunction<+[](lua_State* state) -> int {
                    auto& script = readUserdata<MWScriptVariables>(state, 1, variablesType).mRef;
                    auto& locals = script.getLocals();
                    const double number = checkNumber(state, 3);
                    if (lua_type(state, 2) == LUA_TSTRING)
                    {
                        const auto key = checkString(state, 2);
                        if (!locals.setVar(script.mId, Misc::StringUtils::lowerCase(key), number))
                            throw std::runtime_error(
                                "No variable \"" + std::string(key) + "\" in mwscript " + script.mId.toDebugString());
                    }
                    else
                    {
                        const auto index = collectionIndex(state, 2, locals.getSize(script.mId));
                        if (!index)
                            throw std::runtime_error("Index out of range in mwscript " + script.mId.toDebugString());
                        visitVariable(locals, *index, [number](char, size_t, auto& value) {
                            value = static_cast<std::remove_reference_t<decltype(value)>>(number);
                        });
                    }
                    return 0;
                }>(lua, "__newindex");
                setFunction<+[](lua_State* state) -> int {
                    lua_pushvalue(state, 1);
                    lua_pushinteger(state, 0);
                    pushFunction<+[](lua_State* iter) -> int {
                        auto& script = readUserdata<MWScriptVariables>(iter, lua_upvalueindex(1), variablesType).mRef;
                        auto& locals = script.getLocals();
                        const auto index = static_cast<size_t>(lua_tointeger(iter, lua_upvalueindex(2)));
                        lua_pushinteger(iter, static_cast<int>(index + 1));
                        lua_replace(iter, lua_upvalueindex(2));
                        const auto& compilerLocals
                            = MWBase::Environment::get().getScriptManager()->getLocals(script.mId);
                        return visitVariable(locals, index,
                                   [&](char type, size_t slot, auto value) {
                                       pushString(iter, compilerLocals.get(type)[slot]);
                                       lua_pushnumber(iter, value);
                                   })
                            ? 2
                            : 0;
                    }>(state, 2);
                    return 1;
                }>(lua, "__pairs");
            }
            lua_pop(lua, 1);

            if (luaL_newmetatable(lua, globalsType))
            {
                setFunction<+[](lua_State* state) -> int {
                    pushString(state, "ESM3_GlobalStore{" + std::to_string(globalStore().getSize()) + " globals}");
                    return 1;
                }>(lua, "__tostring");
                setFunction<+[](lua_State* state) -> int {
                    lua_pushnumber(state, static_cast<lua_Number>(globalStore().getSize()));
                    return 1;
                }>(lua, "__len");
                setFunction<+[](lua_State* state) -> int {
                    if (const auto* value = findGlobal(state))
                        lua_pushnumber(state, getGlobalVariableValue(value->mId.serializeText()));
                    else
                        lua_pushnil(state);
                    return 1;
                }>(lua, "__index");
                setFunction<+[](lua_State* state) -> int {
                    if (const auto* value = findGlobal(state))
                        setGlobalVariableValue(value->mId.serializeText(), static_cast<float>(checkNumber(state, 3)));
                    else if (lua_type(state, 2) == LUA_TSTRING)
                        throw std::runtime_error(
                            "No variable \"" + std::string(checkString(state, 2)) + "\" in GlobalStore");
                    return 0;
                }>(lua, "__newindex");
                setFunction<+[](lua_State* state) -> int {
                    lua_pushinteger(state, 0);
                    pushFunction<+[](lua_State* iter) -> int {
                        const auto index = static_cast<size_t>(lua_tointeger(iter, lua_upvalueindex(1)));
                        const auto& store = globalStore();
                        if (index >= store.getSize())
                            return 0;
                        const auto* global = store.at(index);
                        if (!global)
                            return 0;
                        lua_pushinteger(iter, static_cast<int>(index + 1));
                        lua_replace(iter, lua_upvalueindex(1));
                        const auto id = global->mId.serializeText();
                        pushString(iter, id);
                        lua_pushnumber(iter, getGlobalVariableValue(id));
                        return 2;
                    }>(state, 1);
                    return 1;
                }>(lua, "__pairs");
                lua_getglobal(lua, "ipairsForArray");
                lua_setfield(lua, -2, "__ipairs");
            }
            lua_pop(lua, 1);
        }
    }

    void pushNativeValue(lua_State* lua, const MWScriptRef& script)
    {
        LuaUtil::Binding::pushUserdata(lua, scriptType, script);
    }

    void pushMWScriptBindings(const Context& context)
    {
        lua_State* lua = context.mLua->unsafeState();
        registerTypes(lua);
        lua_newtable(lua);

        Native::bind(lua, "getGlobalScript",
            [](std::string_view recordId, std::optional<GObject> player) -> std::optional<MWScriptRef> {
                if (player.has_value() && player->ptr() != MWBase::Environment::get().getWorld()->getPlayerPtr())
                    throw std::runtime_error("Second argument must either be a player or be missing");
                auto scriptId = ESM::RefId::deserializeText(recordId);
                if (MWBase::Environment::get().getScriptManager()->getGlobalScripts().getScriptIfPresent(scriptId))
                    return MWScriptRef{ scriptId, std::nullopt };
                else
                    return std::nullopt;
            });
        Native::bind(lua, "startGlobalScript",
            [context](std::string_view recordId, std::optional<GObject> target, std::optional<GObject> player) -> bool {
                if (player.has_value() && player->ptr() != MWBase::Environment::get().getWorld()->getPlayerPtr())
                    throw std::runtime_error("Third argument must either be a player or be missing");
                ESM::RefId scriptId = ESM::RefId::deserializeText(recordId);
                if (!MWBase::Environment::get().getESMStore()->get<ESM::Script>().search(scriptId))
                    return false;
                // Reject an unavailable target before reporting that the script was queued.
                if (target.has_value())
                    target->ptr();
                context.mLuaManager->addAction(
                    [scriptId, target] {
                        MWBase::Environment::get().getScriptManager()->getGlobalScripts().addScript(
                            scriptId, target ? target->ptr() : MWWorld::Ptr());
                    },
                    "startGlobalScript");
                return true;
            });
        Native::bind(
            lua, "stopGlobalScript", [context](std::string_view recordId, std::optional<GObject> player) -> bool {
                if (player.has_value() && player->ptr() != MWBase::Environment::get().getWorld()->getPlayerPtr())
                    throw std::runtime_error("Second argument must either be a player or be missing");
                ESM::RefId scriptId = ESM::RefId::deserializeText(recordId);
                if (!MWBase::Environment::get().getESMStore()->get<ESM::Script>().search(scriptId))
                    return false;
                context.mLuaManager->addAction(
                    [scriptId] {
                        MWBase::Environment::get().getScriptManager()->getGlobalScripts().removeScript(scriptId);
                    },
                    "stopGlobalScript");
                return true;
            });
        Native::bind(lua, "runResultScript", [context](Native::Value record, const GObject& actor) -> bool {
            const auto* info = readNativeRecord<ESM::DialInfo>(record.lua, record.index);
            if (!info)
                throw std::runtime_error("Expected a dialogue info record");
            if (info->mResultScript.empty())
                return false;
            // Reject an unavailable actor before reporting that execution was queued.
            actor.ptr();
            context.mLuaManager->addAction(
                [script = info->mResultScript, actor] {
                    const MWWorld::Ptr ptr = actor.ptr();
                    const ESM::RefId& scriptId = ptr.getClass().getScript(ptr);
                    // The attached script may not have run yet, so its locals may be uninitialized.
                    if (!scriptId.empty())
                        ptr.getRefData().setLocals(
                            *MWBase::Environment::get().getESMStore()->get<ESM::Script>().find(scriptId));
                    MWBase::Environment::get().getDialogueManager()->executeScript(script, ptr);
                },
                "runResultScript");
            return true;
        });
        Native::bind(
            lua, "getLocalScript", [](const GObject& obj, std::optional<GObject> player) -> std::optional<MWScriptRef> {
                if (player.has_value() && player->ptr() != MWBase::Environment::get().getWorld()->getPlayerPtr())
                    throw std::runtime_error("Second argument must either be a player or be missing");
                auto scriptId = obj.ptr().getRefData().getLocals().getScriptId();
                if (scriptId.empty())
                    return std::nullopt;
                return MWScriptRef{ scriptId, obj };
            });
        Native::bind(lua, "runLocalScript", [context](const GObject& obj, std::optional<GObject> player) -> bool {
            if (player.has_value() && player->ptr() != MWBase::Environment::get().getWorld()->getPlayerPtr())
                throw std::runtime_error("Second argument must either be a player or be missing");
            const MWWorld::Ptr& object = obj.ptr();
            const ESM::RefId scriptId = object.getClass().getScript(object);
            if (scriptId.empty() || !MWBase::Environment::get().getESMStore()->get<ESM::Script>().search(scriptId))
                return false;
            context.mLuaManager->addAction(
                [scriptId, obj] {
                    const MWWorld::Ptr ptr = obj.ptr();
                    ptr.getRefData().setLocals(
                        *MWBase::Environment::get().getESMStore()->get<ESM::Script>().find(scriptId));
                    MWScript::InterpreterContext interpreterContext(&ptr.getRefData().getLocals(), ptr);
                    MWBase::Environment::get().getScriptManager()->run(scriptId, interpreterContext);
                },
                "runLocalScript");
            return true;
        });
        Native::bind(lua, "pauseLocalScript", [context](const GObject& obj, std::optional<GObject> player) -> bool {
            return setLocalScriptEnabled(context, obj, player, false);
        });
        Native::bind(lua, "resumeLocalScript", [context](const GObject& obj, std::optional<GObject> player) -> bool {
            return setLocalScriptEnabled(context, obj, player, true);
        });

        LuaUtil::Binding::setFunction<+[](lua_State* state) -> int {
            const auto player = Native::read<std::optional<GObject>>(state, 1);
            if (player && player->ptr() != MWBase::Environment::get().getWorld()->getPlayerPtr())
                throw std::runtime_error("First argument must either be a player or be missing");
            LuaUtil::Binding::pushUserdata(state, globalsType, false);
            return 1;
        }>(lua, "getGlobalVariables");
        LuaUtil::wrapReadOnly(lua);
    }
}
