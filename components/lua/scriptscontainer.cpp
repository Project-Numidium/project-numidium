#include "scriptscontainer.hpp"

#include <cmath>

#include "readonly.hpp"
#include "scripttracker.hpp"
#include "util.hpp"

#include <components/esm/luascripts.hpp>

namespace
{
    struct ScriptInfo
    {
        std::string_view mInitData;
        const ESM::LuaScript* mSavedData;
    };
}

namespace LuaUtil
{
    static constexpr std::string_view ENGINE_HANDLERS = "engineHandlers";
    static constexpr std::string_view EVENT_HANDLERS = "eventHandlers";

    static constexpr std::string_view INTERFACE_NAME = "interfaceName";
    static constexpr std::string_view INTERFACE = "interface";

    static constexpr std::string_view HANDLER_INIT = "onInit";
    static constexpr std::string_view HANDLER_SAVE = "onSave";
    static constexpr std::string_view HANDLER_LOAD = "onLoad";
    static constexpr std::string_view HANDLER_INTERFACE_OVERRIDE = "onInterfaceOverride";

    int64_t ScriptsContainer::sInstanceCount = 0;

    ScriptsContainer::ScriptsContainer(
        LuaUtil::LuaState* lua, std::string_view namePrefix, ScriptTracker* tracker, bool load)
        : mNamePrefix(namePrefix)
        , mLua(*lua)
        , mThis(std::make_shared<ScriptsContainer*>(this))
        , mTracker(tracker)
    {
        sInstanceCount++;
        registerEngineHandlers({ &mUpdateHandlers });
        if (load)
        {
            LoadedData& data = mData.emplace<LoadedData>();
            mLua.protectedStackCall([&](lua_State* lua) { initInterfaces(lua, data); });
        }
    }

    void ScriptsContainer::printError(int scriptId, std::string_view msg, const std::exception& e) const
    {
        Log(Debug::Error) << mNamePrefix << "[" << scriptPath(scriptId) << "] " << msg << ": " << e.what();
    }

    void ScriptsContainer::addPackage(std::string packageName, lua_State* lua, int index)
    {
        if (lua_type(lua, index) != LUA_TUSERDATA)
            throw std::logic_error("Expected package to be read-only: " + packageName);
        mAPI.insert_or_assign(std::move(packageName), Binding::RegistryRef(lua, index));
    }

    void ScriptsContainer::addV2Global(std::string name, Binding::RegistryRef factory)
    {
        mV2Globals.insert_or_assign(std::move(name), std::move(factory));
    }

    void ScriptsContainer::addPackage(std::string packageName, const Binding::RegistryRef& package)
    {
        auto* lua = mLua.unsafeState();
        Binding::StackGuard guard(lua);
        package.push(lua);
        addPackage(std::move(packageName), lua, -1);
    }

    void ScriptsContainer::initInterfaces(lua_State* lua, LoadedData& data)
    {
        lua_newtable(lua);
        data.mPublicInterfaces = Binding::RegistryRef(lua, -1);
        wrapReadOnly(lua);
        addPackage("openmw.interfaces", lua, -1);
        lua_pop(lua, 1);
    }

    bool ScriptsContainer::addCustomScript(int scriptId, std::string_view initData)
    {
        assert(mLua.getConfiguration().isCustomScript(scriptId));
        bool ok = false;
        mLua.protectedStackCall([&](lua_State* lua) {
            Binding::RegistryRef onInit, onLoad;
            ok = addScript(lua, scriptId, onInit, onLoad);
            if (ok && onInit)
                callOnInit(lua, scriptId, onInit, initData);
        });
        return ok;
    }

    void ScriptsContainer::addAutoStartedScripts()
    {
        mLua.protectedStackCall([&](lua_State* lua) {
            for (const auto& [scriptId, data] : mAutoStartScripts)
            {
                Binding::RegistryRef onInit, onLoad;
                bool ok = addScript(lua, scriptId, onInit, onLoad);
                if (ok && onInit)
                    callOnInit(lua, scriptId, onInit, data);
            }
        });
    }

    bool ScriptsContainer::addScript(
        lua_State* lua, int scriptId, Binding::RegistryRef& onInit, Binding::RegistryRef& onLoad)
    {
        assert(scriptId >= 0 && scriptId < static_cast<int>(mLua.getConfiguration().size()));
        if (hasScript(scriptId))
            return false; // already present

        LoadedData& data = ensureLoaded();
        if (data.mScripts.count(scriptId) != 0)
            return false; // bail if the script we're adding was auto started

        const VFS::Path::Normalized& path = scriptPath(scriptId);
        std::string debugName = mNamePrefix;
        debugName.push_back('[');
        debugName.append(path);
        debugName.push_back(']');

        Script& script = data.mScripts[scriptId];
        lua_newtable(lua);
        setScriptId(lua, -1, ScriptId{ this, scriptId });
        Binding::pushString(lua, debugName);
        lua_setfield(lua, -2, sScriptDebugNameKey.data());
        script.mHiddenData = Binding::RegistryRef(lua, -1);
        lua_pop(lua, 1);
        script.mPath = path;
        script.mStats.mAvgInstructionCount = 0;

        const auto oldMemoryUsageIt = mRemovedScriptsMemoryUsage.find(scriptId);
        if (oldMemoryUsageIt != mRemovedScriptsMemoryUsage.end())
        {
            script.mStats.mMemoryUsage = oldMemoryUsageIt->second;
            mRemovedScriptsMemoryUsage.erase(oldMemoryUsageIt);
        }
        else
            script.mStats.mMemoryUsage = 0;

        const int top = lua_gettop(lua);
        try
        {
            static const std::map<std::string, Binding::RegistryRef> noGlobals;
            const auto& globals = std::string_view(path).ends_with(".v2.lua") ? mV2Globals : noGlobals;
            mLua.pushSandboxResult(path, debugName, mAPI, script.mHiddenData, globals);
            if (lua_isnil(lua, -1))
            {
                lua_pop(lua, 1);
                return true;
            }
            if (lua_type(lua, -1) != LUA_TTABLE)
                throw std::runtime_error("A script must return a table");
            Binding::RegistryRef engineHandlers, eventHandlers;
            lua_pushnil(lua);
            while (lua_next(lua, top + 1))
            {
                const auto sectionName = Binding::checkString(lua, -2);
                if (sectionName == ENGINE_HANDLERS)
                    engineHandlers = Binding::RegistryRef(lua, -1);
                else if (sectionName == EVENT_HANDLERS)
                    eventHandlers = Binding::RegistryRef(lua, -1);
                else if (sectionName == INTERFACE_NAME)
                    script.mInterfaceName = Binding::checkString(lua, -1);
                else if (sectionName == INTERFACE)
                {
                    if (lua_type(lua, -1) == LUA_TTABLE)
                        wrapReadOnly(lua);
                    else if (lua_type(lua, -1) != LUA_TUSERDATA)
                        throw std::runtime_error("Expected a script interface table");
                    script.mInterface = Binding::RegistryRef(lua, -1);
                }
                else
                    Log(Debug::Error) << "Not supported section '" << sectionName << "' in " << debugName;
                lua_pop(lua, 1);
            }
            lua_pop(lua, 1);
            if (engineHandlers)
            {
                engineHandlers.push(lua);
                if (lua_type(lua, -1) != LUA_TTABLE)
                    throw std::runtime_error("Expected a table of engine handlers");
                lua_pushnil(lua);
                while (lua_next(lua, top + 1))
                {
                    const auto handlerName = Binding::checkString(lua, -2);
                    if (lua_type(lua, -1) != LUA_TFUNCTION)
                        throw std::runtime_error("Expected an engine handler function");
                    Binding::RegistryRef fn(lua, -1);
                    if (handlerName == HANDLER_INIT)
                        onInit = std::move(fn);
                    else if (handlerName == HANDLER_LOAD)
                        onLoad = std::move(fn);
                    else if (handlerName == HANDLER_SAVE)
                        script.mOnSave = std::move(fn);
                    else if (handlerName == HANDLER_INTERFACE_OVERRIDE)
                        script.mOnOverride = std::move(fn);
                    else
                    {
                        auto it = mEngineHandlers.find(handlerName);
                        if (it == mEngineHandlers.end())
                            Log(Debug::Error) << "Not supported handler '" << handlerName << "' in " << debugName;
                        else
                            insertHandler(it->second->mList, scriptId, std::move(fn));
                    }
                    lua_pop(lua, 1);
                }
                lua_pop(lua, 1);
            }
            if (eventHandlers)
            {
                eventHandlers.push(lua);
                if (lua_type(lua, -1) != LUA_TTABLE)
                    throw std::runtime_error("Expected a table of event handlers");
                lua_pushnil(lua);
                while (lua_next(lua, top + 1))
                {
                    const auto eventName = Binding::checkString(lua, -2);
                    if (lua_type(lua, -1) != LUA_TFUNCTION)
                        throw std::runtime_error("Expected an event handler function");
                    auto it = data.mEventHandlers.find(eventName);
                    if (it == data.mEventHandlers.end())
                        it = data.mEventHandlers.emplace(std::string(eventName), EventHandlerList()).first;
                    insertHandler(it->second, scriptId, Binding::RegistryRef(lua, -1));
                    lua_pop(lua, 1);
                }
                lua_pop(lua, 1);
            }

            if (script.mInterfaceName.empty() == static_cast<bool>(script.mInterface))
            {
                Log(Debug::Error) << debugName << ": 'interfaceName' should always be used together with 'interface'";
                script.mInterfaceName.clear();
                script.mInterface = {};
            }
            else if (script.mInterface)
                insertInterface(scriptId, script);

            return true;
        }
        catch (std::exception& e)
        {
            lua_settop(lua, top);
            for (auto& [_, handlers] : mEngineHandlers)
                removeHandler(handlers->mList, scriptId);
            for (auto& [_, handlers] : data.mEventHandlers)
                removeHandler(handlers, scriptId);
            auto iter = data.mScripts.find(scriptId);
            mRemovedScriptsMemoryUsage[scriptId] = iter->second.mStats.mMemoryUsage;
            data.mScripts.erase(iter);
            Log(Debug::Error) << "Can't start " << debugName << "; " << e.what();
            return false;
        }
    }

    bool ScriptsContainer::hasScript(int scriptId) const
    {
        return std::visit(
            [&](auto&& variant) {
                using T = std::decay_t<decltype(variant)>;
                if constexpr (std::is_same_v<T, UnloadedData>)
                {
                    for (const ESM::LuaScript& script : variant.mScripts)
                    {
                        if (script.mScriptId == scriptId)
                            return true;
                    }
                    return false;
                }
                else
                {
                    static_assert(std::is_same_v<T, LoadedData>, "Non-exhaustive visitor");
                    return variant.mScripts.count(scriptId) != 0;
                }
            },
            mData);
    }

    void ScriptsContainer::removeScript(int scriptId)
    {
        LoadedData& data = ensureLoaded();
        auto scriptIter = data.mScripts.find(scriptId);
        if (scriptIter == data.mScripts.end())
            return; // no such script
        Script& script = scriptIter->second;
        if (script.mInterface)
            removeInterface(scriptId, script);
        mRemovedScriptsMemoryUsage[scriptId] = script.mStats.mMemoryUsage;
        data.mScripts.erase(scriptIter);
        for (auto& [_, handlers] : mEngineHandlers)
            removeHandler(handlers->mList, scriptId);
        for (auto& [_, handlers] : data.mEventHandlers)
            removeHandler(handlers, scriptId);
    }

    void ScriptsContainer::insertInterface(int scriptId, const Script& script)
    {
        assert(script.mInterface);
        const Script* prev = nullptr;
        const Script* next = nullptr;
        int nextId = 0;
        LoadedData& data = ensureLoaded();
        for (const auto& [otherId, otherScript] : data.mScripts)
        {
            if (scriptId == otherId || script.mInterfaceName != otherScript.mInterfaceName)
                continue;
            if (otherId < scriptId)
                prev = &otherScript;
            else
            {
                next = &otherScript;
                nextId = otherId;
                break;
            }
        }
        if (prev && script.mOnOverride)
            callOverride(scriptId, script.mOnOverride, &prev->mInterface);
        if (next && next->mOnOverride)
            callOverride(nextId, next->mOnOverride, &script.mInterface);
        if (next == nullptr)
            setPublicInterface(data, script.mInterfaceName, &script.mInterface);
    }

    void ScriptsContainer::removeInterface(int scriptId, const Script& script)
    {
        assert(script.mInterface);
        const Script* prev = nullptr;
        const Script* next = nullptr;
        int nextId = 0;
        LoadedData& data = ensureLoaded();
        for (const auto& [otherId, otherScript] : data.mScripts)
        {
            if (scriptId == otherId || script.mInterfaceName != otherScript.mInterfaceName)
                continue;
            if (otherId < scriptId)
                prev = &otherScript;
            else
            {
                next = &otherScript;
                nextId = otherId;
                break;
            }
        }
        if (next)
        {
            if (next->mOnOverride)
                callOverride(nextId, next->mOnOverride, prev ? &prev->mInterface : nullptr);
        }
        else
            setPublicInterface(data, script.mInterfaceName, prev ? &prev->mInterface : nullptr);
    }

    void ScriptsContainer::callOverride(
        int scriptId, const Binding::RegistryRef& handler, const Binding::RegistryRef* interface)
    {
        lua_State* lua = mLua.unsafeState();
        const int top = lua_gettop(lua);
        try
        {
            handler.push(lua);
            if (interface)
                interface->push(lua);
            else
                lua_pushnil(lua);
            LuaState::callScript({ this, scriptId }, lua, 1, 0);
        }
        catch (const std::exception& e)
        {
            lua_settop(lua, top);
            printError(scriptId, "onInterfaceOverride failed", e);
        }
    }

    void ScriptsContainer::setPublicInterface(
        LoadedData& data, std::string_view name, const Binding::RegistryRef* interface)
    {
        lua_State* lua = mLua.unsafeState();
        data.mPublicInterfaces.push(lua);
        Binding::pushString(lua, name);
        if (interface)
            interface->push(lua);
        else
            lua_pushnil(lua);
        lua_rawset(lua, -3);
        lua_pop(lua, 1);
    }

    void ScriptsContainer::insertHandler(std::vector<Handler>& list, int scriptId, Binding::RegistryRef fn)
    {
        size_t pos = list.size();
        list.emplace_back();
        while (pos > 0 && list[pos - 1].mScriptId > scriptId)
        {
            list[pos] = std::move(list[pos - 1]);
            pos--;
        }
        list[pos].mScriptId = scriptId;
        list[pos].mFn = std::move(fn);
    }

    void ScriptsContainer::removeHandler(std::vector<Handler>& list, int scriptId)
    {
        list.erase(
            std::remove_if(list.begin(), list.end(), [scriptId](const Handler& h) { return h.mScriptId == scriptId; }),
            list.end());
    }

    void ScriptsContainer::receiveEvent(std::string_view eventName, std::string_view eventData)
    {
        LoadedData& data = ensureLoaded();
        auto it = data.mEventHandlers.find(eventName);
        if (it == data.mEventHandlers.end())
            return;
        mLua.protectedStackCall([&](lua_State* lua) {
            try
            {
                LuaUtil::pushDeserialized(lua, eventData, mSerializer);
            }
            catch (std::exception& e)
            {
                Log(Debug::Error) << mNamePrefix << " can not parse eventData for '" << eventName << "': " << e.what();
                return;
            }
            const int argument = lua_gettop(lua);
            EventHandlerList& list = it->second;
            for (size_t i = list.size(); i > 0; --i)
            {
                const Handler& h = list[i - 1];
                try
                {
                    h.mFn.push(lua);
                    lua_pushvalue(lua, argument);
                    LuaState::callScript({ this, h.mScriptId }, lua, 1, 1);
                    const bool stop = lua_type(lua, -1) == LUA_TBOOLEAN && !lua_toboolean(lua, -1);
                    lua_pop(lua, 1);
                    if (stop)
                        break; // Skip other handlers if 'false' was returned.
                }
                catch (std::exception& e)
                {
                    Log(Debug::Error) << mNamePrefix << "[" << scriptPath(h.mScriptId) << "] eventHandler[" << eventName
                                      << "] failed. " << e.what();
                }
            }
        });
    }

    void ScriptsContainer::registerEngineHandlers(std::initializer_list<EngineHandlerList*> handlers)
    {
        for (EngineHandlerList* h : handlers)
            mEngineHandlers[h->mName] = h;
    }

    void ScriptsContainer::callOnInit(
        lua_State* lua, int scriptId, const Binding::RegistryRef& onInit, std::string_view data)
    {
        const int top = lua_gettop(lua);
        try
        {
            onInit.push(lua);
            pushDeserialized(lua, data, mSerializer);
            LuaState::callScript({ this, scriptId }, lua, 1, 0);
        }
        catch (std::exception& e)
        {
            lua_settop(lua, top);
            printError(scriptId, "onInit failed", e);
        }
    }

    void ScriptsContainer::save(ESM::LuaScripts& data)
    {
        if (const UnloadedData* unloadedData = std::get_if<UnloadedData>(&mData))
        {
            data.mScripts = unloadedData->mScripts;
            return;
        }
        mLua.protectedStackCall([&](lua_State* lua) { save(lua, data); });
    }

    void ScriptsContainer::save(lua_State* lua, ESM::LuaScripts& data)
    {
        if (const UnloadedData* unloadedData = std::get_if<UnloadedData>(&mData))
        {
            data.mScripts = unloadedData->mScripts;
            return;
        }
        const auto& loadedData = std::get<LoadedData>(mData);
        const double currentRealTime = getRealTime();
        std::map<int, std::vector<ESM::LuaTimer>> timers;
        auto saveTimerFn = [&](const Timer& timer, TimerType timerType) {
            if (!timer.mSerializable)
                return;
            ESM::LuaTimer savedTimer;
            savedTimer.mTime = timer.mTime;
            if (timerType == TimerType::REAL_TIME)
                savedTimer.mTime = timer.mTime > currentRealTime ? (timer.mTime - currentRealTime) : 0.0;
            savedTimer.mType = timerType;
            savedTimer.mCallbackName = std::get<std::string>(timer.mCallback);
            savedTimer.mCallbackArgument = timer.mSerializedArg;
            timers[timer.mScriptId].push_back(std::move(savedTimer));
        };
        for (const Timer& timer : loadedData.mSimulationTimersQueue)
            saveTimerFn(timer, TimerType::SIMULATION_TIME);
        for (const Timer& timer : loadedData.mGameTimersQueue)
            saveTimerFn(timer, TimerType::GAME_TIME);
        for (const Timer& timer : loadedData.mRealTimeTimersQueue)
            saveTimerFn(timer, TimerType::REAL_TIME);
        data.mScripts.clear();
        for (auto& [scriptId, script] : loadedData.mScripts)
        {
            ESM::LuaScript savedScript;
            savedScript.mScriptId = scriptId;
            if (script.mOnSave)
            {
                const int top = lua_gettop(lua);
                try
                {
                    script.mOnSave.push(lua);
                    LuaState::callScript({ this, scriptId }, lua, 0, 1);
                    savedScript.mData = serialize(lua, -1, mSerializer);
                    lua_pop(lua, 1);
                }
                catch (std::exception& e)
                {
                    lua_settop(lua, top);
                    printError(scriptId, "onSave failed", e);
                }
            }
            auto timersIt = timers.find(scriptId);
            if (timersIt != timers.end())
                savedScript.mTimers = std::move(timersIt->second);
            data.mScripts.push_back(std::move(savedScript));
        }
    }

    void ScriptsContainer::load(const ESM::LuaScripts& data)
    {
        removeAllScripts();
        const ScriptsConfiguration& cfg = mLua.getConfiguration();

        std::map<int, ScriptInfo> scripts;
        for (const auto& [scriptId, initData] : mAutoStartScripts)
            scripts[scriptId] = { initData, nullptr };
        for (const ESM::LuaScript& s : data.mScripts)
        {
            std::optional<int> scriptId = cfg.mapId(s.mScriptId);
            if (!scriptId)
            {
                Log(Debug::Verbose) << "Ignoring " << mNamePrefix << "[" << s.mScriptId << "]; script not registered";
                continue;
            }
            auto it = scripts.find(*scriptId);
            if (it != scripts.end())
                it->second.mSavedData = &s;
            else if (cfg.isCustomScript(*scriptId))
                scripts[*scriptId] = { cfg[*scriptId].mInitializationData, &s };
            else
                Log(Debug::Verbose) << "Ignoring " << mNamePrefix << "[" << cfg[*scriptId].mScriptPath
                                    << "]; this script is not allowed here";
        }

        mLua.protectedStackCall([&](lua_State* lua) {
            UnloadedData& container = ensureUnloaded(lua);

            for (const auto& [scriptId, scriptInfo] : scripts)
            {
                if (scriptInfo.mSavedData == nullptr)
                    continue;
                ESM::LuaScript& script = container.mScripts.emplace_back(*scriptInfo.mSavedData);
                script.mScriptId = scriptId;
                if (!script.mData.empty())
                {
                    const int top = lua_gettop(lua);
                    try
                    {
                        pushDeserialized(lua, script.mData, mSavedDataDeserializer);
                        script.mData = serialize(lua, -1, mSerializer);
                        lua_pop(lua, 1);
                    }
                    catch (std::exception& e)
                    {
                        lua_settop(lua, top);
                        printError(scriptId, "onLoad failed", e);
                        script.mData.clear();
                    }
                }
                for (auto it = script.mTimers.begin(); it != script.mTimers.end();)
                {
                    const int top = lua_gettop(lua);
                    try
                    {
                        pushDeserialized(lua, it->mCallbackArgument, mSavedDataDeserializer);
                        // It is important if the order of content files was changed. The deserialize-serialize
                        // procedure updates refnums, so timer.mSerializedArg may be not equal to
                        // savedTimer.mCallbackArgument.
                        it->mCallbackArgument = serialize(lua, -1, mSerializer);
                        lua_pop(lua, 1);
                        ++it;
                    }
                    catch (std::exception& e)
                    {
                        lua_settop(lua, top);
                        printError(scriptId, "can not load timer", e);
                        it = script.mTimers.erase(it);
                    }
                }
            }
        });
    }

    ScriptsContainer::LoadedData& ScriptsContainer::ensureLoaded()
    {
        mRequiredLoading = true;
        if (LoadedData* data = std::get_if<LoadedData>(&mData))
            return *data;
        UnloadedData& unloadedData = std::get<UnloadedData>(mData);
        std::vector<ESM::LuaScript> savedScripts = std::move(unloadedData.mScripts);
        LoadedData& data = mData.emplace<LoadedData>();

        const ScriptsConfiguration& cfg = mLua.getConfiguration();

        std::map<int, ScriptInfo> scripts;
        for (const auto& [scriptId, initData] : mAutoStartScripts)
            scripts[scriptId] = { initData, nullptr };
        for (const ESM::LuaScript& s : savedScripts)
        {
            auto it = scripts.find(s.mScriptId);
            if (it != scripts.end())
                it->second.mSavedData = &s;
            else if (cfg.isCustomScript(s.mScriptId))
                scripts[s.mScriptId] = { cfg[s.mScriptId].mInitializationData, &s };
        }

        mLua.protectedStackCall([&](lua_State* lua) {
            initInterfaces(lua, data);

            const double currentRealTime = getRealTime();

            for (const auto& [scriptId, scriptInfo] : scripts)
            {
                Binding::RegistryRef onInit, onLoad;
                if (!addScript(lua, scriptId, onInit, onLoad))
                    continue;
                if (scriptInfo.mSavedData == nullptr)
                {
                    if (onInit)
                        callOnInit(lua, scriptId, onInit, scriptInfo.mInitData);
                    continue;
                }
                if (onLoad)
                {
                    const int top = lua_gettop(lua);
                    try
                    {
                        onLoad.push(lua);
                        pushDeserialized(lua, scriptInfo.mSavedData->mData, mSerializer);
                        pushDeserialized(lua, scriptInfo.mInitData, mSerializer);
                        LuaState::callScript({ this, scriptId }, lua, 2, 0);
                    }
                    catch (std::exception& e)
                    {
                        lua_settop(lua, top);
                        printError(scriptId, "onLoad failed", e);
                    }
                }
                for (const ESM::LuaTimer& savedTimer : scriptInfo.mSavedData->mTimers)
                {
                    Timer timer;
                    timer.mCallback = savedTimer.mCallbackName;
                    timer.mSerializable = true;
                    timer.mScriptId = scriptId;
                    timer.mTime = savedTimer.mType == TimerType::REAL_TIME ? (currentRealTime + savedTimer.mTime)
                                                                           : savedTimer.mTime;

                    const int top = lua_gettop(lua);
                    try
                    {
                        pushDeserialized(lua, savedTimer.mCallbackArgument, mSerializer);
                        timer.mArg = Binding::RegistryRef(lua, -1);
                        // It is important if the order of content files was changed. The deserialize-serialize
                        // procedure updates refnums, so timer.mSerializedArg may be not equal to
                        // savedTimer.mCallbackArgument.
                        timer.mSerializedArg = serialize(lua, -1, mSerializer);
                        lua_pop(lua, 1);

                        if (savedTimer.mType == TimerType::GAME_TIME)
                            data.mGameTimersQueue.push_back(std::move(timer));
                        else if (savedTimer.mType == TimerType::REAL_TIME)
                            data.mRealTimeTimersQueue.push_back(std::move(timer));
                        else
                            data.mSimulationTimersQueue.push_back(std::move(timer));
                    }
                    catch (std::exception& e)
                    {
                        lua_settop(lua, top);
                        printError(scriptId, "can not load timer", e);
                    }
                }
            }
        });

        std::make_heap(data.mSimulationTimersQueue.begin(), data.mSimulationTimersQueue.end());
        std::make_heap(data.mGameTimersQueue.begin(), data.mGameTimersQueue.end());
        std::make_heap(data.mRealTimeTimersQueue.begin(), data.mRealTimeTimersQueue.end());

        if (mTracker)
            mTracker->onLoad(*this);

        return data;
    }

    ScriptsContainer::UnloadedData& ScriptsContainer::ensureUnloaded(lua_State* lua)
    {
        if (UnloadedData* data = std::get_if<UnloadedData>(&mData))
            return *data;
        UnloadedData data;
        save(lua, data);
        mAPI.erase("openmw.interfaces");
        UnloadedData& out = mData.emplace<UnloadedData>(std::move(data));
        for (auto& [_, handlers] : mEngineHandlers)
            handlers->mList.clear();
        mRequiredLoading = false;
        return out;
    }

    ScriptsContainer::~ScriptsContainer()
    {
        sInstanceCount--;
        *mThis = nullptr;
    }

    // Note: shouldn't be called from destructor because mEngineHandlers has pointers on
    // external objects that are already removed during child class destruction.
    void ScriptsContainer::removeAllScripts()
    {
        std::visit(
            [&](auto&& variant) {
                using T = std::decay_t<decltype(variant)>;
                if constexpr (std::is_same_v<T, UnloadedData>)
                {
                    variant.mScripts.clear();
                }
                else if constexpr (std::is_same_v<T, LoadedData>)
                {
                    for (auto& [id, script] : variant.mScripts)
                    {
                        mRemovedScriptsMemoryUsage[id] = script.mStats.mMemoryUsage;
                    }
                    variant.mScripts.clear();
                    for (auto& [_, handlers] : mEngineHandlers)
                        handlers->mList.clear();
                    variant.mEventHandlers.clear();
                    variant.mSimulationTimersQueue.clear();
                    variant.mGameTimersQueue.clear();
                    variant.mRealTimeTimersQueue.clear();
                    lua_State* lua = mLua.unsafeState();
                    variant.mPublicInterfaces.push(lua);
                    lua_pushnil(lua);
                    while (lua_next(lua, -2))
                    {
                        lua_pop(lua, 1);
                        lua_pushvalue(lua, -1);
                        lua_pushnil(lua);
                        lua_rawset(lua, -4);
                    }
                    lua_pop(lua, 1);
                }
            },
            mData);
    }

    ScriptsContainer::Script& ScriptsContainer::getScript(int scriptId)
    {
        LoadedData& data = ensureLoaded();
        auto it = data.mScripts.find(scriptId);
        if (it == data.mScripts.end())
            throw std::logic_error("Script doesn't exist");
        return it->second;
    }

    void ScriptsContainer::registerTimerCallback(
        int scriptId, std::string_view callbackName, Binding::RegistryRef callback)
    {
        getScript(scriptId).mRegisteredCallbacks.emplace(std::string(callbackName), std::move(callback));
    }

    void ScriptsContainer::insertTimer(std::vector<Timer>& timerQueue, Timer&& t)
    {
        timerQueue.push_back(std::move(t));
        std::push_heap(timerQueue.begin(), timerQueue.end());
    }

    void ScriptsContainer::setupSerializableTimer(
        TimerType type, double time, int scriptId, std::string_view callbackName, lua_State* lua, int index)
    {
        Timer t;
        t.mCallback = std::string(callbackName);
        t.mScriptId = scriptId;
        t.mSerializable = true;
        t.mTime = time;
        t.mArg = Binding::RegistryRef(lua, index);
        t.mSerializedArg = serialize(lua, index, mSerializer);
        LoadedData& data = ensureLoaded();

        if (type == TimerType::REAL_TIME)
            insertTimer(data.mRealTimeTimersQueue, std::move(t));
        else
            insertTimer(
                type == TimerType::GAME_TIME ? data.mGameTimersQueue : data.mSimulationTimersQueue, std::move(t));
    }

    void ScriptsContainer::setupUnsavableTimer(TimerType type, double time, int scriptId, Binding::RegistryRef callback)
    {
        Timer t;
        t.mScriptId = scriptId;
        t.mSerializable = false;
        t.mTime = time;

        t.mCallback = mTemporaryCallbackCounter;
        getScript(t.mScriptId).mTemporaryCallbacks.emplace(mTemporaryCallbackCounter, std::move(callback));
        mTemporaryCallbackCounter++;
        LoadedData& data = ensureLoaded();

        if (type == TimerType::REAL_TIME)
            insertTimer(data.mRealTimeTimersQueue, std::move(t));
        else
            insertTimer(
                type == TimerType::GAME_TIME ? data.mGameTimersQueue : data.mSimulationTimersQueue, std::move(t));
    }

    void ScriptsContainer::callTimer(const Timer& t)
    {
        try
        {
            Script& script = getScript(t.mScriptId);
            lua_State* lua = mLua.unsafeState();
            if (t.mSerializable)
            {
                const std::string& callbackName = std::get<std::string>(t.mCallback);
                auto it = script.mRegisteredCallbacks.find(callbackName);
                if (it == script.mRegisteredCallbacks.end())
                    throw std::logic_error("Callback '" + callbackName + "' doesn't exist");
                it->second.push(lua);
                t.mArg.push(lua);
                LuaState::callScript({ this, t.mScriptId }, lua, 1, 0);
            }
            else
            {
                int64_t id = std::get<int64_t>(t.mCallback);
                script.mTemporaryCallbacks.at(id).push(lua);
                script.mTemporaryCallbacks.erase(id);
                LuaState::callScript({ this, t.mScriptId }, lua, 0, 0);
            }
        }
        catch (std::exception& e)
        {
            printError(t.mScriptId, "callTimer failed", e);
        }
    }

    void ScriptsContainer::updateTimerQueue(std::vector<Timer>& timerQueue, double time)
    {
        while (!timerQueue.empty() && timerQueue.front().mTime <= time)
        {
            std::pop_heap(timerQueue.begin(), timerQueue.end());
            Timer timer = std::move(timerQueue.back());
            timerQueue.pop_back();
            callTimer(timer);
        }
    }

    void ScriptsContainer::processTimers(double simulationTime, double gameTime, double realTime, bool isPaused)
    {
        mLua.protectedStackCall([&](lua_State*) {
            LoadedData& data = ensureLoaded();
            if (!isPaused)
            {
                updateTimerQueue(data.mSimulationTimersQueue, simulationTime);
                updateTimerQueue(data.mGameTimersQueue, gameTime);
            }
            updateTimerQueue(data.mRealTimeTimersQueue, realTime);
        });
    }

    static constexpr float instructionCountAvgCoef = 1.0f / 30; // averaging over approximately 30 frames

    float ScriptsContainer::decayedInstructionCount(const Script& script) const
    {
        // averageValue = averageValue * (1-c) + newValue * c, once per frame. Frames the script
        // sat out only decay it, so they fold into a single power instead of being walked.
        constexpr float decayPerFrame = 1 - instructionCountAvgCoef;
        const int64_t frames = mStatsFrame - script.mStatsFrame;
        if (frames <= 0 || script.mStats.mAvgInstructionCount == 0)
            return script.mStats.mAvgInstructionCount;
        const float decay = frames == 1 ? decayPerFrame : std::pow(decayPerFrame, static_cast<float>(frames));
        const float decayed = script.mStats.mAvgInstructionCount * decay;
        return decayed < 5 ? 0 : decayed; // speeding up converge to zero if newValue is zero
    }

    void ScriptsContainer::addInstructionCount(int scriptId, int64_t instructionCount)
    {
        if (LoadedData* data = std::get_if<LoadedData>(&mData))
        {
            auto it = data->mScripts.find(scriptId);
            if (it != data->mScripts.end())
            {
                Script& script = it->second;
                script.mStats.mAvgInstructionCount = decayedInstructionCount(script);
                script.mStatsFrame = mStatsFrame;
                script.mStats.mAvgInstructionCount += instructionCount * instructionCountAvgCoef;
            }
        }
    }

    void ScriptsContainer::addMemoryUsage(int scriptId, int64_t memoryDelta)
    {
        int64_t* usage = std::visit(
            [&](auto&& variant) {
                using T = std::decay_t<decltype(variant)>;
                if constexpr (std::is_same_v<T, LoadedData>)
                {
                    auto it = variant.mScripts.find(scriptId);
                    if (it != variant.mScripts.end())
                        return &it->second.mStats.mMemoryUsage;
                }
                auto [rIt, _] = mRemovedScriptsMemoryUsage.emplace(scriptId, 0);
                return &rIt->second;
            },
            mData);
        *usage += memoryDelta;

        if (mLua.getSettings().mLogMemoryUsage)
        {
            int64_t after = *usage;
            int64_t before = after - memoryDelta;
            // Logging only if one of the most significant bits of used memory size was changed.
            // Otherwise it is too verbose.
            if ((before ^ after) * 8 > after)
                Log(Debug::Verbose) << mNamePrefix << "[" << scriptPath(scriptId) << "] memory usage " << before
                                    << " -> " << after;
        }
    }

    void ScriptsContainer::collectStats(std::vector<ScriptStats>& stats) const
    {
        stats.resize(mLua.getConfiguration().size());
        if (const LoadedData* data = std::get_if<LoadedData>(&mData))
        {
            for (auto& [id, script] : data->mScripts)
            {
                stats[id].mAvgInstructionCount += decayedInstructionCount(script);
                stats[id].mMemoryUsage += script.mStats.mMemoryUsage;
            }
        }
        for (auto& [id, mem] : mRemovedScriptsMemoryUsage)
            stats[id].mMemoryUsage += mem;
    }

    ScriptsContainerWeakPtr ScriptsContainer::getWeakPointer() const
    {
        return ScriptsContainerWeakPtr(mThis);
    }

    ScriptsContainer::Script::~Script()
    {
        if (mHiddenData)
        {
            lua_State* lua = mHiddenData.state();
            mHiddenData.push(lua);
            setScriptId(lua, -1, std::nullopt);
            lua_pop(lua, 1);
        }
    }
}
