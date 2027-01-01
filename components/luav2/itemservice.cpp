#include "itemservice.hpp"

#include "worldbindings.hpp"

#include <cmath>

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    namespace
    {
        WorldBindings& bindings(lua_State* lua)
        {
            return *static_cast<WorldBindings*>(lua_touserdata(lua, lua_upvalueindex(1)));
        }

        // Use the existing stack attribute codec. These values follow splits, participate
        // in merge equality and are only replicated with a visible item.
        std::string propertyKey(std::string_view name)
        {
            if (name.empty() || name.size() > 51 || name.find('\0') != name.npos)
                throw std::invalid_argument("Expected an item property name of 1 to 51 bytes");
            return "ItemProperty:" + std::string(name);
        }

        int registerProperty(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto name = checkString(lua, 2);
            const auto type = checkString(lua, 3);
            if (view.world().mEvaluating || name == "Condition" || name == "Charge" || name == "Soul"
                || (type != "Number" && type != "Boolean" && type != "String" && type != "RecordId"))
                throw std::invalid_argument("Invalid item property declaration");
            const auto [it, inserted] = view.mItemProperties.emplace(propertyKey(name), type);
            if (!inserted && it->second != type)
                throw std::invalid_argument("Conflicting item property type");
            return 0;
        }

        void readProperty(lua_State* lua, WorldBindings& view, Attributes& values, std::string_view name, int index)
        {
            const auto key = propertyKey(name);
            const auto schema = view.mItemProperties.find(key);
            if (schema == view.mItemProperties.end())
                throw std::invalid_argument("Unknown item property");
            const auto& type = schema->second;
            if (lua_isnil(lua, index))
                values.erase(key);
            else if (type == "Boolean" && lua_isboolean(lua, index))
                values[key] = checkBoolean(lua, index);
            else if (type == "Number" && lua_type(lua, index) == LUA_TNUMBER && std::isfinite(checkNumber(lua, index)))
                values[key] = checkNumber(lua, index);
            else if ((type == "String" || type == "RecordId") && lua_type(lua, index) == LUA_TSTRING)
            {
                const std::string value(checkString(lua, index));
                if (value.size() > 512 || value.find('\0') != value.npos
                    || (type == "RecordId" && (value.empty() || !view.world().record("record:" + value))))
                    throw std::invalid_argument("Invalid item text or record ID");
                values[key] = value;
            }
            else
                throw std::invalid_argument("Incorrect item property type");
        }

        int getProperty(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto item = checkObject(lua, 2, view);
            if (!item->mState.mStack)
                throw std::invalid_argument("Expected a stack");
            const auto& fields = item->mState.mAttributes;
            const auto it = fields.find(propertyKey(checkString(lua, 3)));
            if (it == fields.end())
                lua_pushnil(lua);
            else if (const auto* number = std::get_if<double>(&it->second))
                lua_pushnumber(lua, *number);
            else if (const auto* flag = std::get_if<bool>(&it->second))
                lua_pushboolean(lua, *flag);
            else
                pushString(lua, std::get<std::string>(it->second));
            return 1;
        }

        int setProperty(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto item = checkObject(lua, 2, view);
            auto state = item->mState;
            readProperty(lua, view, state.mAttributes, checkString(lua, 3), 4);
            updateItem(view.world(), item, std::move(state));
            return 0;
        }
    }

    void registerItemService(Runtime& runtime, WorldBindings& view)
    {
        const auto readers = [&view](lua_State* lua) {
            lua_pushlightuserdata(lua, &view);
            setFunction<getProperty>(lua, "GetProperty", 1);
        };
        runtime.registerService(Role::Client, "ItemService", readers);
        runtime.registerService(Role::Server, "ItemService", [readers, &view](lua_State* lua) {
            readers(lua);
            lua_pushlightuserdata(lua, &view);
            setFunction<registerProperty>(lua, "RegisterProperty", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<setProperty>(lua, "SetProperty", 1);
        });
    }

    // Preserve the original numeric and soul fields for existing scripts and save files.
    void readItemProperties(lua_State* lua, int index, WorldBindings& view, ItemStack& stack, Attributes& attributes)
    {
        luaL_checktype(lua, index, LUA_TTABLE);
        lua_pushnil(lua);
        while (lua_next(lua, index))
        {
            const auto key = checkString(lua, -2);
            if (key == "Soul")
            {
                const auto id = checkString(lua, -1);
                if (id.size() > 255 || id.find('\0') != id.npos)
                    throw std::invalid_argument("Invalid soul ID");
                stack.mLegacy.mSoul = id;
            }
            else if (key == "Condition" || key == "Charge")
            {
                const auto value = checkNumber(lua, -1);
                if (!(value >= 0 && value <= INT32_MAX) || (key == "Condition" && value != std::floor(value)))
                    throw std::invalid_argument("Invalid item condition or charge");
                if (key == "Condition")
                    stack.mLegacy.mCondition = static_cast<int>(value);
                else
                    stack.mLegacy.mCharge = static_cast<float>(value);
            }
            else
                readProperty(lua, view, attributes, key, -1);
            lua_pop(lua, 1);
        }
    }

    void updateItem(World& world, const ObjectPtr& item, ObjectState state)
    {
        if (state.mAttributes.size() + item->mPrivate.size() > 96)
            throw std::invalid_argument("Too many stack properties");
        const auto bag = world.find(state.mParent);
        if (world.mEvaluating || !world.authority() || !state.mStack || !bag || bag->mState.mKind != Kind::Inventory
            || bag->mState.mRevision == UINT32_MAX || state.mRevision == UINT32_MAX)
            throw std::invalid_argument("Expected an inventory stack on SERVER");
        if (state.mStack != item->mState.mStack || state.mAttributes != item->mState.mAttributes)
        {
            ++state.mRevision;
            auto parent = bag->mState;
            ++parent.mRevision;
            world.put(std::move(state), true);
            world.put(std::move(parent));
            world.mInventoryDirty = true;
        }
    }
}
