#include "persistenceservice.hpp"

#include "worldbindings.hpp"

#include <cmath>
#include <stdexcept>

namespace LuaV2
{
    namespace
    {
        using namespace LuaUtil::Binding;
        using Data = Persistence::Value;

        int requestAutosave(lua_State* lua)
        {
            auto& view = *static_cast<WorldBindings*>(lua_touserdata(lua, lua_upvalueindex(1)));
            view.world().mAutosaveRequested = true;
            return 0;
        }

        struct Reader
        {
            std::size_t mRemaining = Persistence::maxValueBytes;
            unsigned mNodes = 0;

            std::string string(lua_State* lua, int index)
            {
                const auto text = checkString(lua, index);
                if (text.size() > mRemaining)
                    throw std::length_error("Page too large");
                mRemaining -= text.size();
                return std::string(text);
            }

            Data read(lua_State* lua, int index, unsigned depth = 0)
            {
                if (depth > 32 || ++mNodes > 65536 || !lua_checkstack(lua, 4))
                    throw std::length_error("Persistent value exceeds nesting or element limit");
                switch (lua_type(lua, index))
                {
                    case LUA_TBOOLEAN:
                        return Data{ checkBoolean(lua, index) };
                    case LUA_TNUMBER:
                        return Data{ checkNumber(lua, index) };
                    case LUA_TSTRING:
                        return Data{ string(lua, index) };
                    case LUA_TTABLE:
                        break;
                    default:
                        throw std::invalid_argument("Unsupported persistent value");
                }
                Data::Map map;
                Data::Array array;
                const auto size = lua_objlen(lua, index);
                if (size > 65536)
                    throw std::length_error("Persistent array too large");
                int count = 0;
                lua_pushnil(lua);
                while (lua_next(lua, index))
                {
                    if (size)
                    {
                        if (lua_type(lua, -2) != LUA_TNUMBER)
                            throw std::invalid_argument("Expected a dense array");
                        const double key = checkNumber(lua, -2);
                        if (!(key >= 1 && key <= size && std::floor(key) == key))
                            throw std::invalid_argument("Invalid array index");
                        ++count;
                    }
                    else
                    {
                        if (lua_type(lua, -2) != LUA_TSTRING)
                            throw std::invalid_argument("Expected string keys");
                        map.emplace(string(lua, -2), read(lua, lua_gettop(lua), depth + 1));
                    }
                    lua_pop(lua, 1);
                }
                if (!size)
                    return Data{ std::move(map) };
                if (count != size)
                    throw std::invalid_argument("Sparse arrays cannot be saved");
                for (int i = 1; i <= count; ++i)
                {
                    lua_rawgeti(lua, index, i);
                    array.push_back(read(lua, lua_gettop(lua), depth + 1));
                    lua_pop(lua, 1);
                }
                return Data{ std::move(array) };
            }
        };

        void push(lua_State* lua, const Data& value)
        {
            if (!lua_checkstack(lua, 4))
                throw std::length_error("Page exceeds stack limit");
            if (auto map = std::get_if<Data::Map>(&value.mData))
            {
                lua_newtable(lua);
                for (const auto& [name, entry] : *map)
                {
                    pushString(lua, name);
                    push(lua, entry);
                    lua_rawset(lua, -3);
                }
            }
            else if (auto array = std::get_if<Data::Array>(&value.mData))
            {
                lua_newtable(lua);
                int index = 0;
                for (const auto& entry : *array)
                {
                    push(lua, entry);
                    lua_rawseti(lua, -2, ++index);
                }
            }
            else if (auto number = std::get_if<double>(&value.mData))
                lua_pushnumber(lua, *number);
            else if (auto integer = std::get_if<std::int64_t>(&value.mData))
                lua_pushnumber(lua, static_cast<double>(*integer));
            else if (auto text = std::get_if<std::string>(&value.mData))
                pushString(lua, *text);
            else if (auto flag = std::get_if<bool>(&value.mData))
                lua_pushboolean(lua, *flag);
            else
                lua_pushnil(lua);
        }

        int encode(lua_State* lua)
        {
            const auto bytes = Persistence::serialize(Reader{}.read(lua, 2));
            lua_pushlstring(lua, reinterpret_cast<const char*>(bytes.data()), bytes.size());
            return 1;
        }

        int decode(lua_State* lua)
        {
            const auto text = checkString(lua, 2);
            push(lua, Persistence::deserialize(std::as_bytes(std::span(text.data(), text.size()))));
            return 1;
        }

        template <bool Write>
        int page(lua_State* lua)
        {
            auto& view = *static_cast<WorldBindings*>(lua_touserdata(lua, lua_upvalueindex(1)));
            const auto scope = checkString(lua, 2);
            auto* pages = &view.world().mWorldPages;
            if (scope != "World")
            {
                const auto actor = checkObject(lua, 3, view);
                if (actor->mState.mKind != Kind::Actor || (scope != "Character" && scope != "CharacterWorld"))
                    throw std::invalid_argument("Invalid character page scope");
                pages = scope == "Character" ? &actor->pages().mPortable : &actor->pages().mLocal;
            }
            const auto space = checkString(lua, 4);
            const auto name = checkString(lua, 5);
            const auto key = std::string(space) + "/" + std::string(name);
            if (name.empty() || space.empty() || space.find('/') != std::string_view::npos
                || key.size() > 256 || key.find('\0') != std::string::npos)
                throw std::invalid_argument("Invalid persistence key");
            if constexpr (Write)
            {
                if (view.world().mEvaluating)
                    throw std::logic_error("Cannot write while evaluating an action");
                if (lua_isnil(lua, 6))
                    pages->erase(key);
                else
                {
                    auto data = Reader{}.read(lua, 6);
                    Persistence::serialize(data); // Reject unsavable values before publishing.
                    pages->insert_or_assign(key, std::move(data));
                }
                view.world().mSimulationDirty = true;
                return 0;
            }
            const auto it = pages->find(key);
            if (it == pages->end())
                lua_pushnil(lua);
            else
                push(lua, it->second);
            return 1;
        }
    }

    void registerPersistence(Runtime& runtime, WorldBindings& view, Role role)
    {
        runtime.registerService(role, "PersistenceService", [&](lua_State* lua) {
            LuaUtil::Binding::setFunction<encode>(lua, "Encode");
            LuaUtil::Binding::setFunction<decode>(lua, "Decode");
            if (role != Role::Server)
                return;
            lua_pushlightuserdata(lua, &view);
            LuaUtil::Binding::setFunction<page<false>>(lua, "Get", 1);
            lua_pushlightuserdata(lua, &view);
            LuaUtil::Binding::setFunction<page<true>>(lua, "Set", 1);
            lua_pushlightuserdata(lua, &view);
            LuaUtil::Binding::setFunction<requestAutosave>(lua, "RequestAutosave", 1);
            view.mPersistenceService = LuaUtil::Binding::RegistryRef(lua, -1);
        });
    }
}
