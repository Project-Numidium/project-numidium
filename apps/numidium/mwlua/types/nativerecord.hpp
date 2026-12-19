#ifndef MWLUA_NATIVE_RECORD_BINDINGS_H
#define MWLUA_NATIVE_RECORD_BINDINGS_H

#include "../contentbindings.hpp"
#include "../recordvalue.hpp"

#include <components/esm/path.hpp>
#include <components/lua/sharedvalues.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/resource/resourcesystem.hpp>

#include "apps/numidium/mwbase/environment.hpp"

namespace MWLua::Types
{
    template <class T>
    const T* testView(lua_State* lua, int index)
    {
        return static_cast<const T*>(testUserdata(lua, index, typeid(T).name()));
    }

    template <class T>
    T& checkView(lua_State* lua)
    {
        return *static_cast<T*>(luaL_checkudata(lua, 1, typeid(T).name()));
    }

    template <class T>
    void pushView(lua_State* lua, T value)
    {
        LuaUtil::Binding::pushUserdata(lua, typeid(T).name(), std::move(value));
    }

    template <class T>
    void beginView(lua_State* lua)
    {
        luaL_newmetatable(lua, typeid(T).name());
    }

    inline void finishArrayView(lua_State* lua)
    {
        setArrayIteration(lua);
        lua_pop(lua, 1);
    }

    template <class T>
    void pushField(lua_State* lua, const T& value)
    {
        using namespace LuaUtil::Binding;
        if constexpr (std::is_same_v<T, ESM::RefId>)
            LuaUtil::pushRefId(lua, value);
        else if constexpr (std::is_same_v<T, ESM::Path>)
            pushString(lua, value.getOriginal());
        else if constexpr (std::is_same_v<T, Misc::Color>)
            LuaUtil::pushMathValue(lua, value);
        else if constexpr (std::is_same_v<T, bool>)
            lua_pushboolean(lua, value);
        else if constexpr (std::is_arithmetic_v<T> || std::is_enum_v<T>)
            lua_pushnumber(lua, static_cast<lua_Number>(value));
        else
            pushString(lua, value);
    }

    template <class T>
    void pushField(lua_State* lua, const std::optional<T>& value)
    {
        if (value)
            pushField(lua, *value);
        else
            lua_pushnil(lua);
    }

    template <class T>
    T readField(lua_State* lua, int index)
    {
        using namespace LuaUtil::Binding;
        if constexpr (std::is_same_v<T, ESM::RefId>)
            return lua_isnil(lua, index) ? ESM::RefId() : ESM::RefId::deserializeText(checkString(lua, index));
        else if constexpr (std::is_same_v<T, ESM::Path>)
        {
            ESM::Path path;
            path = checkString(lua, index);
            return path;
        }
        else if constexpr (std::is_same_v<T, std::string> || std::is_same_v<T, std::string_view>)
            return T(checkString(lua, index));
        else if constexpr (std::is_same_v<T, bool>)
            return checkBoolean(lua, index);
        else if constexpr (std::is_integral_v<T>)
            return checkInteger<T>(lua, index);
        else if constexpr (std::is_floating_point_v<T>)
            return static_cast<T>(checkNumber(lua, index));
        else
        {
            const auto value = LuaUtil::readMathValue<T>(lua, index);
            if (!value)
                throw std::runtime_error("Invalid record field type");
            return *value;
        }
    }

    template <class T>
    T readFinite(lua_State* lua, int index)
    {
        const auto value = readField<T>(lua, index);
        if (!std::isfinite(value))
            throw std::invalid_argument("Value must be a finite number");
        return value;
    }

    class DraftTable
    {
    public:
        DraftTable(lua_State* lua, int index)
            : mLua(lua)
            , mIndex(LuaUtil::Binding::absoluteIndex(lua, index))
        {
            if (!lua_istable(lua, index))
                throw std::runtime_error("Expected a record draft table");
        }

        template <class Function>
        void withField(const char* key, Function function) const
        {
            lua_getfield(mLua, mIndex, key);
            if (!lua_isnil(mLua, -1))
                function(mLua, lua_gettop(mLua));
            lua_pop(mLua, 1);
        }

        template <class T>
        std::optional<T> get(const char* key) const
        {
            std::optional<T> result;
            withField(key, [&](lua_State* lua, int index) { result = readField<T>(lua, index); });
            return result;
        }

        template <class T>
        void assign(const char* key, T& field) const
        {
            withField(key, [&](lua_State* lua, int index) {
                if constexpr (std::is_floating_point_v<T>)
                    field = readFinite<T>(lua, index);
                else
                    field = readField<T>(lua, index);
            });
        }

        void model(ESM::Path& field) const
        {
            if (auto path = get<std::string>("model"))
                field = Misc::ResourceHelpers::meshPathForESM3(*path);
        }

        template <class T, class Flag>
        void flag(const char* key, T& flags, Flag mask) const
        {
            if (const auto value = get<bool>(key))
            {
                if (*value)
                    flags |= mask;
                else
                    flags &= ~mask;
            }
        }

        template <class T, class Flag>
        void reverseFlag(const char* key, T& flags, Flag mask) const
        {
            if (const auto value = get<bool>(key))
            {
                if (*value)
                    flags &= ~mask;
                else
                    flags |= mask;
            }
        }

        template <class T, bool Mutable = true>
        T fromTemplate() const
        {
            T result;
            result.blank();
            withField("template", [&](lua_State* lua, int index) {
                if (const auto* record = readNativeRecord<T>(lua, index))
                    result = *record;
                else if constexpr (Mutable)
                {
                    if (const auto* writable = readMutableRecord<T>(lua, index))
                    {
                        result = writable->find();
                        return;
                    }
                    throw std::runtime_error("Invalid record template");
                }
                else
                    throw std::runtime_error("Invalid record template");
            });
            return result;
        }

    private:
        lua_State* mLua;
        int mIndex;
    };

    template <auto Member, auto... Nested, class T>
    decltype(auto) recordMember(T& record)
    {
        if constexpr (sizeof...(Nested) == 0)
            return (record.*Member);
        else
            return recordMember<Nested...>(record.*Member);
    }

    template <class T, bool Writable, class Payload = std::conditional_t<Writable, MutableRecord<T>, RecordValue<T>>,
        bool WritableInStore = false>
    class RecordFields
    {

        static auto& payload(lua_State* lua)
        {
            return *static_cast<Payload*>(luaL_checkudata(lua, 1, typeid(Payload).name()));
        }

        static const T& read(lua_State* lua)
        {
            if constexpr (Writable)
                return payload(lua).find();
            else
                return *payload(lua).mRecord;
        }

    public:
        RecordFields(lua_State* lua, std::string_view name)
            : mLua(lua)
        {
            using namespace LuaUtil::Binding;
            luaL_newmetatable(lua, typeid(Payload).name());
            pushString(lua, name);
            setFunction<+[](lua_State* state) -> int {
                const auto name = checkString(state, lua_upvalueindex(1));
                if constexpr (requires { read(state).mId; })
                    pushString(state, std::format("{}[{}]", name, id(state).toDebugString()));
                else if constexpr (requires { read(state).mName; })
                    pushString(state, std::format("{}[{}]", name, read(state).mName));
                else
                    pushString(state, name);
                return 1;
            }>(lua, "__tostring", 1);
            lua_newtable(lua);
            mGetters = lua_gettop(lua);
            lua_newtable(lua);
            mSetters = lua_gettop(lua);
            lua_newtable(lua);
            mMethods = lua_gettop(lua);
        }

        static ESM::RefId id(lua_State* lua)
        {
            if constexpr (Writable)
                return payload(lua).mId;
            else
                return ESM::RefId(read(lua).mId);
        }

        void idProperty(bool serializeEmpty, const char* key = "id")
        {
            using namespace LuaUtil::Binding;
            lua_pushvalue(mLua, mGetters);
            lua_pushboolean(mLua, serializeEmpty);
            setFunction<+[](lua_State* lua) -> int {
                if (lua_toboolean(lua, lua_upvalueindex(1)))
                    pushString(lua, id(lua).serializeText());
                else
                    LuaUtil::pushRefId(lua, id(lua));
                return 1;
            }>(mLua, key, 1);
            lua_pop(mLua, 1);
        }

        template <auto Get, auto Set = nullptr>
        void stackProperty(const char* key)
        {
            using namespace LuaUtil::Binding;
            lua_pushvalue(mLua, mGetters);
            setFunction<+[](lua_State* lua) -> int {
                Get(lua, payload(lua));
                return 1;
            }>(mLua, key);
            lua_pop(mLua, 1);
            if constexpr ((Writable || WritableInStore) && !std::is_same_v<decltype(Set), std::nullptr_t>)
            {
                lua_pushvalue(mLua, mSetters);
                setFunction<+[](lua_State* lua) -> int {
                    Set(lua, payload(lua), 2);
                    return 0;
                }>(mLua, key);
                lua_pop(mLua, 1);
            }
        }

        template <auto Get, auto Set = nullptr>
        void property(const char* key)
        {
            constexpr auto getter = [](lua_State* lua, const Payload&) { pushField(lua, Get(read(lua))); };
            if constexpr (!std::is_same_v<decltype(Set), std::nullptr_t> && (Writable || WritableInStore))
                stackProperty<getter, [](lua_State* lua, Payload& value, int index) {
                    if constexpr (Writable)
                        Set(value.find(), lua, index);
                    else
                        Set(*const_cast<T*>(value.mRecord), lua, index);
                }>(key);
            else
                stackProperty<getter>(key);
        }
        template <auto... Member>
        void field(const char* key)
        {
            property<[](const T& value) -> const auto& { return recordMember<Member...>(value); },
                [](T& value, lua_State* lua, int index) {
                    auto& destination = recordMember<Member...>(value);
                    using Field = std::remove_cvref_t<decltype(destination)>;
                    if constexpr (std::is_floating_point_v<Field>)
                        destination = readFinite<Field>(lua, index);
                    else
                        destination = readField<Field>(lua, index);
                }>(key);
        }

        template <bool Reverse, auto Mask, auto... Member>
        void flagProperty(const char* key)
        {
            property<[](const T& value) { return ((recordMember<Member...>(value) & Mask) != 0) != Reverse; },
                [](T& value, lua_State* lua, int index) {
                    auto& flags = recordMember<Member...>(value);
                    if (readField<bool>(lua, index) != Reverse)
                        flags |= Mask;
                    else
                        flags &= ~Mask;
                }>(key);
        }

        template <auto Mask, auto... Member>
        void flag(const char* key)
        {
            flagProperty<false, Mask, Member...>(key);
        }

        template <auto Mask, auto... Member>
        void reverseFlag(const char* key)
        {
            flagProperty<true, Mask, Member...>(key);
        }

        void model()
        {
            property<[](const T& value) {
                return std::string(Misc::ResourceHelpers::correctMeshPath(value.mModel.getNormalized()).value());
            },
                [](T& value, lua_State* lua, int index) {
                    value.mModel = Misc::ResourceHelpers::meshPathForESM3(LuaUtil::Binding::checkString(lua, index));
                }>("model");
        }

        void icon()
        {
            property<[](const T& value) {
                const auto& vfs = *MWBase::Environment::get().getResourceSystem()->getVFS();
                return Misc::ResourceHelpers::correctIconPath(value.mIcon.getNormalized(), vfs);
            },
                [](T& value, lua_State* lua, int index) { value.mIcon = LuaUtil::Binding::checkString(lua, index); }>(
                "icon");
        }

        template <int (*Method)(lua_State*, const T&)>
        void method(const char* key)
        {
            using namespace LuaUtil::Binding;
            lua_pushvalue(mLua, mMethods);
            setFunction<+[](lua_State* lua) -> int { return Method(lua, read(lua)); }>(mLua, key);
            lua_pop(mLua, 1);
        }

        void finish()
        {
            using namespace LuaUtil::Binding;
            const int meta = mGetters - 1;
            lua_pushvalue(mLua, mGetters);
            lua_pushvalue(mLua, mMethods);
            pushFunction<+[](lua_State* lua) -> int {
                lua_pushvalue(lua, 2);
                lua_rawget(lua, lua_upvalueindex(1));
                if (!lua_isnil(lua, -1))
                {
                    lua_pushvalue(lua, 1);
                    call(lua, 1, 1);
                }
                else
                {
                    lua_pushvalue(lua, 2);
                    lua_rawget(lua, lua_upvalueindex(2));
                }
                return 1;
            }>(mLua, 2);
            lua_setfield(mLua, meta, "__index");
            lua_pushvalue(mLua, mSetters);
            pushFunction<+[](lua_State* lua) -> int {
                lua_pushvalue(lua, 2);
                lua_rawget(lua, lua_upvalueindex(1));
                if (lua_isnil(lua, -1))
                    throw std::runtime_error("Record property is read-only");
                lua_pushvalue(lua, 1);
                lua_pushvalue(lua, 3);
                call(lua, 2, 0);
                return 0;
            }>(mLua, 1);
            lua_setfield(mLua, meta, "__newindex");
            lua_pop(mLua, 4);
        }

    private:
        lua_State* mLua;
        int mGetters;
        int mSetters;
        int mMethods;
    };

    template <auto Parse>
    void addDraftFunction(lua_State* lua)
    {
        LuaUtil::Binding::setFunction<+[](lua_State* state) -> int {
            pushDraft(state, Parse(state, 1));
            return 1;
        }>(lua, "createRecordDraft");
    }
}

#endif
