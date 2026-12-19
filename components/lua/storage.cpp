#include "storage.hpp"

#include <cmath>

#include "callback.hpp"
#include "readonly.hpp"
#include "serialization.hpp"

#include <cassert>
#include <fstream>
#include <vector>

#include <components/debug/debuglog.hpp>

namespace LuaUtil
{
    namespace
    {
        constexpr char sectionMetatable[] = "Numidium.StorageSection";

        void requireTable(lua_State* lua, int index)
        {
            if (lua_type(lua, index) != LUA_TTABLE)
                throw std::runtime_error("Expected a storage table");
        }
    }

    LuaStorage::~LuaStorage()
    {
        // Lua userdata can retain a section. Release registry references before the VM starts to close.
        for (const auto& [_, section] : mData)
        {
            section->mValues.clear();
            section->mCallbacks.clear();
            section->mMenuScriptsCallbacks.clear();
        }
    }

    LuaStorage::Value::Value(lua_State* lua, int index)
        : mSerializedValue(serialize(lua, index))
    {
    }

    LuaStorage::Section::Section(LuaStorage* storage, std::string name)
        : mStorage(storage)
        , mSectionName(std::move(name))
    {
    }

    LuaStorage::Section::~Section() = default;

    void LuaStorage::Value::pushCopy(lua_State* lua) const
    {
        pushDeserialized(lua, mSerializedValue);
    }

    void LuaStorage::Value::pushReadOnly(lua_State* lua) const
    {
        if (mReadOnlyValue)
            mReadOnlyValue.push(lua);
        else
        {
            pushDeserialized(lua, mSerializedValue, nullptr, true);
            mReadOnlyValue = Binding::RegistryRef(lua, -1);
        }
    }

    const LuaStorage::Value& LuaStorage::Section::get(std::string_view key) const
    {
        mStorage->checkIfActive();
        static const Value empty;
        auto it = mValues.find(key);
        return it == mValues.end() ? empty : it->second;
    }

    void LuaStorage::Section::runCallbacks(std::optional<std::string_view> changedKey)
    {
        mStorage->mRunningCallbacks.insert(this);
        const auto notify = [&](auto& list) {
            std::erase_if(list, [](const Callback& callback) { return !callback.isValid(); });
            const auto pending = list;
            for (const Callback& callback : pending)
                callback.notifyStorage(mSectionName, changedKey);
        };
        notify(mCallbacks);
        notify(mMenuScriptsCallbacks);
        mStorage->mRunningCallbacks.erase(this);
    }

    void LuaStorage::Section::checkCallbackRecursion() const
    {
        if (mStorage->mRunningCallbacks.contains(this))
            throw std::runtime_error(
                "Storage handler shouldn't change the storage section it handles (leads to an infinite recursion)");
        if (mStorage->mRunningCallbacks.size() > 10)
            throw std::runtime_error(
                "Too many subscribe callbacks triggering in a chain, likely an infinite recursion");
    }

    void LuaStorage::Section::set(lua_State* lua, std::string_view key, int index)
    {
        mStorage->checkIfActive();
        checkCallbackRecursion();
        if (!lua_isnoneornil(lua, index))
            mValues.insert_or_assign(std::string(key), Value(lua, index));
        else if (auto it = mValues.find(key); it != mValues.end())
            mValues.erase(it);
        if (mStorage->mListener)
            mStorage->mListener->valueChanged(lua, mSectionName, key, index);
        runCallbacks(key);
    }

    void LuaStorage::Section::setAll(lua_State* lua, int index)
    {
        mStorage->checkIfActive();
        checkCallbackRecursion();
        index = Binding::absoluteIndex(lua, index);
        decltype(mValues) replacement;
        if (!lua_isnoneornil(lua, index))
        {
            requireTable(lua, index);
            lua_pushnil(lua);
            while (lua_next(lua, index))
            {
                replacement.emplace(Binding::checkString(lua, -2), Value(lua, -1));
                lua_pop(lua, 1);
            }
        }
        mValues.swap(replacement);
        if (mStorage->mListener)
            mStorage->mListener->sectionReplaced(lua, mSectionName, index);
        runCallbacks(std::nullopt);
    }

    void LuaStorage::Section::pushTable(lua_State* lua) const
    {
        mStorage->checkIfActive();
        lua_newtable(lua);
        for (const auto& [key, value] : mValues)
        {
            Binding::pushString(lua, key);
            value.pushCopy(lua);
            lua_rawset(lua, -3);
        }
    }

    LuaStorage::SectionView& LuaStorage::SectionView::get(lua_State* lua)
    {
        return *static_cast<SectionView*>(luaL_checkudata(lua, 1, sectionMetatable));
    }

    LuaStorage::Section& LuaStorage::SectionView::writable() const
    {
        if (mReadOnly)
            throw std::runtime_error("Access to storage is read only");
        return *mSection;
    }

    void LuaStorage::registerSection(lua_State* lua)
    {
        if (luaL_newmetatable(lua, sectionMetatable))
        {
            lua_newtable(lua);
            Binding::setFunction<+[](lua_State* l) -> int {
                SectionView::get(l).mSection->get(Binding::checkString(l, 2)).pushReadOnly(l);
                return 1;
            }>(lua, "get");
            Binding::setFunction<+[](lua_State* l) -> int {
                SectionView::get(l).mSection->get(Binding::checkString(l, 2)).pushCopy(l);
                return 1;
            }>(lua, "getCopy");
            Binding::setFunction<+[](lua_State* l) -> int {
                SectionView::get(l).mSection->pushTable(l);
                return 1;
            }>(lua, "asTable");
            Binding::setFunction<+[](lua_State* l) -> int {
                auto& view = SectionView::get(l);
                auto& callbacks
                    = view.mForMenuScripts ? view.mSection->mMenuScriptsCallbacks : view.mSection->mCallbacks;
                if (!callbacks.empty() && callbacks.size() == callbacks.capacity())
                    std::erase_if(callbacks, [](const Callback& callback) { return !callback.isValid(); });
                callbacks.push_back(Callback::fromLua(l, 2));
                return 0;
            }>(lua, "subscribe");
            Binding::setFunction<+[](lua_State* l) -> int {
                SectionView::get(l).writable().setAll(l, 2);
                return 0;
            }>(lua, "reset");
            Binding::setFunction<+[](lua_State* l) -> int {
                SectionView::get(l).writable().mLifeTime = Section::Temporary;
                return 0;
            }>(lua, "removeOnExit");
            Binding::setFunction<+[](lua_State* l) -> int {
                auto& section = SectionView::get(l).writable();
                const auto lifeTime = Binding::checkNumber(l, 2);
                if (lifeTime != static_cast<int>(Section::Persistent)
                    && lifeTime != static_cast<int>(Section::GameSession)
                    && lifeTime != static_cast<int>(Section::Temporary))
                    throw std::runtime_error("Invalid storage lifetime");
                section.mLifeTime = static_cast<Section::LifeTime>(static_cast<int>(lifeTime));
                return 0;
            }>(lua, "setLifeTime");
            Binding::setFunction<+[](lua_State* l) -> int {
                SectionView::get(l).writable().set(l, Binding::checkString(l, 2), 3);
                return 0;
            }>(lua, "set");
            lua_setfield(lua, -2, "__index");
        }
        lua_pop(lua, 1);
    }

    template <bool ReadOnly, bool Menu>
    int LuaStorage::section(lua_State* lua)
    {
        auto* storage = static_cast<LuaStorage*>(lua_touserdata(lua, lua_upvalueindex(1)));
        storage->pushSection(lua, Binding::checkString(lua, 1), ReadOnly, Menu);
        return 1;
    }

    int LuaStorage::allSections(lua_State* lua)
    {
        auto* storage = static_cast<LuaStorage*>(lua_touserdata(lua, lua_upvalueindex(1)));
        storage->pushAllSections(lua);
        return 1;
    }

    void LuaStorage::pushPackage(lua_State* lua, Context context, LuaStorage* global, LuaStorage* player)
    {
        registerSection(lua);
        lua_newtable(lua);
        lua_newtable(lua);
        lua_pushinteger(lua, Section::Persistent);
        lua_setfield(lua, -2, "Persistent");
        lua_pushinteger(lua, Section::GameSession);
        lua_setfield(lua, -2, "GameSession");
        lua_pushinteger(lua, Section::Temporary);
        lua_setfield(lua, -2, "Temporary");
        wrapReadOnly(lua, true);
        lua_setfield(lua, -2, "LIFE_TIME");

        if (context != Context::Load)
        {
            lua_pushlightuserdata(lua, global);
            if (context == Context::Global)
            {
                Binding::setFunction<section<false>>(lua, "globalSection", 1);
                lua_pushlightuserdata(lua, global);
                Binding::setFunction<allSections>(lua, "allGlobalSections", 1);
            }
            else
                Binding::setFunction<section<true>>(lua, "globalSection", 1);
        }
        if (context == Context::Player || context == Context::Menu || context == Context::Load)
        {
            lua_pushlightuserdata(lua, player);
            switch (context)
            {
                case Context::Player:
                    Binding::setFunction<section<false>>(lua, "playerSection", 1);
                    break;
                case Context::Menu:
                    Binding::setFunction<section<false, true>>(lua, "playerSection", 1);
                    break;
                default:
                    Binding::setFunction<section<true>>(lua, "playerSection", 1);
                    break;
            }
            if (context != Context::Load)
            {
                lua_pushlightuserdata(lua, player);
                Binding::setFunction<allSections>(lua, "allPlayerSections", 1);
            }
        }
        wrapReadOnly(lua);
    }

    void LuaStorage::clearTemporaryAndRemoveCallbacks()
    {
        auto it = mData.begin();
        while (it != mData.end())
        {
            it->second->mCallbacks.clear();
            if (it->second->mLifeTime == Section::Temporary)
            {
                it->second->mMenuScriptsCallbacks.clear();
                it->second->mValues.clear();
                it = mData.erase(it);
            }
            else
                ++it;
        }
    }

    void LuaStorage::load(lua_State* lua, const std::filesystem::path& path)
    {
        assert(mData.empty());
        const int top = lua_gettop(lua);
        try
        {
            const auto fileSize = std::filesystem::file_size(path);
            Log(Debug::Info) << "Loading Lua storage \"" << path << "\" (" << fileSize << " bytes)";
            if (fileSize == 0)
                throw std::runtime_error("Storage file has zero length");
            std::ifstream file(path, std::ios::binary);
            if (!file)
                throw std::runtime_error("Failed to open storage file");
            const std::string serialized((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
            if (serialized.size() != fileSize)
                throw std::runtime_error("Failed to read storage file");

            pushDeserialized(lua, serialized);
            if (lua_type(lua, -1) != LUA_TTABLE)
                throw std::runtime_error("Storage data is not a table");
            lua_pushnil(lua);
            while (lua_next(lua, top + 1))
            {
                const auto& section = getSection(Binding::checkString(lua, -2));
                requireTable(lua, -1);
                const int table = lua_gettop(lua);
                lua_pushnil(lua);
                while (lua_next(lua, table))
                {
                    section->set(lua, Binding::checkString(lua, -2), lua_gettop(lua));
                    lua_pop(lua, 1);
                }
                lua_pop(lua, 1);
            }
        }
        catch (const std::exception& e)
        {
            Log(Debug::Error) << "Cannot read \"" << path << "\": " << e.what();
        }
        lua_settop(lua, top);
    }

    void LuaStorage::save(lua_State* lua, const std::filesystem::path& path) const
    {
        lua_newtable(lua);
        for (const auto& [name, section] : mData)
        {
            if (section->mLifeTime == Section::Persistent && !section->mValues.empty())
            {
                Binding::pushString(lua, name);
                section->pushTable(lua);
                lua_rawset(lua, -3);
            }
        }
        const std::string serialized = serialize(lua, -1);
        lua_pop(lua, 1);
        Log(Debug::Info) << "Saving Lua storage \"" << path << "\" (" << serialized.size() << " bytes)";
        std::ofstream file(path, std::ios::binary);
        file.write(serialized.data(), serialized.size());
    }

    const std::shared_ptr<LuaStorage::Section>& LuaStorage::getSection(std::string_view name)
    {
        checkIfActive();
        if (auto it = mData.find(name); it != mData.end())
            return it->second;
        auto section = std::make_shared<Section>(this, std::string(name));
        name = section->mSectionName;
        return mData.emplace(name, std::move(section)).first->second;
    }

    void LuaStorage::pushSection(lua_State* lua, std::string_view name, bool readOnly, bool forMenuScripts)
    {
        registerSection(lua);
        Binding::pushUserdata(lua, sectionMetatable, SectionView{ getSection(name), readOnly, forMenuScripts });
    }

    void LuaStorage::pushAllSections(lua_State* lua, bool readOnly)
    {
        checkIfActive();
        lua_newtable(lua);
        for (const auto& [name, _] : mData)
        {
            Binding::pushString(lua, name);
            pushSection(lua, name, readOnly);
            lua_rawset(lua, -3);
        }
    }

    void LuaStorage::visitValues(lua_State* lua, std::string_view section, const std::function<void()>& visitor) const
    {
        const auto it = mData.find(section);
        if (it == mData.end())
            return;
        checkIfActive();
        for (const auto& [key, value] : it->second->mValues)
        {
            value.pushReadOnly(lua);
            visitor();
            lua_pop(lua, 1);
        }
    }

    float LuaStorage::getNumber(lua_State* lua, std::string_view section, std::string_view key, float fallback)
    {
        const auto it = mData.find(section);
        if (it == mData.end())
            return fallback;
        it->second->get(key).pushReadOnly(lua);
        const float value = lua_isnumber(lua, -1) ? static_cast<float>(lua_tonumber(lua, -1)) : fallback;
        lua_pop(lua, 1);
        return std::isfinite(value) ? value : fallback;
    }

    bool LuaStorage::getBoolean(lua_State* lua, std::string_view section, std::string_view key, bool fallback)
    {
        const auto it = mData.find(section);
        if (it == mData.end())
            return fallback;
        it->second->get(key).pushReadOnly(lua);
        const bool result = lua_isboolean(lua, -1) ? lua_toboolean(lua, -1) != 0 : fallback;
        lua_pop(lua, 1);
        return result;
    }

    void LuaStorage::setSingleValue(lua_State* lua, std::string_view section, std::string_view key, int index)
    {
        getSection(section)->set(lua, key, Binding::absoluteIndex(lua, index));
    }

    void LuaStorage::setSectionValues(lua_State* lua, std::string_view section, int index)
    {
        getSection(section)->setAll(lua, index);
    }

    void LuaStorage::checkIfActive() const
    {
        if (!mActive)
            throw std::logic_error("Trying to access inactive storage");
    }
}
