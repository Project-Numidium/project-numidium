#include "classbindings.hpp"

#include <algorithm>
#include <span>

#include <components/esm3/loadclas.hpp>

#include "idcollectionbindings.hpp"
#include "recordstore.hpp"
#include "types/nativerecord.hpp"

namespace MWLua
{
    namespace
    {
        constexpr char classArrayType[] = "ESM3_MutableClassStatIds";
        using ClassData = ESM::Class::CLDTstruct;
        using namespace LuaUtil::Binding;

        struct ClassStatArray
        {
            MutableRecord<ESM::Class> mClass;
            std::span<ESM::RefId> (*mArray)(ESM::Class&);
        };

        auto& checkArray(lua_State* lua)
        {
            return *static_cast<ClassStatArray*>(luaL_checkudata(lua, 1, classArrayType));
        }

        void registerClassArray(lua_State* lua)
        {
            if (luaL_newmetatable(lua, classArrayType))
            {
                setFunction<+[](lua_State* state) -> int {
                    auto& view = checkArray(state);
                    lua_pushinteger(state, static_cast<int>(view.mArray(view.mClass.find()).size()));
                    return 1;
                }>(lua, "__len");
                setFunction<+[](lua_State* state) -> int {
                    auto& view = checkArray(state);
                    const auto array = view.mArray(view.mClass.find());
                    if (const auto index = collectionIndex(state, 2, array.size()))
                        LuaUtil::pushRefId(state, array[*index]);
                    else
                        lua_pushnil(state);
                    return 1;
                }>(lua, "__index");
                setFunction<+[](lua_State* state) -> int {
                    auto& view = checkArray(state);
                    const auto array = view.mArray(view.mClass.find());
                    const auto index = collectionIndex(state, 2, array.size());
                    if (!index)
                        throw std::runtime_error("index out of range");
                    array[*index] = ESM::RefId::deserializeText(checkString(state, 3));
                    return 0;
                }>(lua, "__newindex");
                setArrayIteration(lua);
            }
            lua_pop(lua, 1);
        }

        void readStatArray(lua_State* lua, int index, std::span<ESM::RefId> destination)
        {
            if (lua_isnil(lua, index))
                std::ranges::fill(destination, ESM::RefId());
            else if (auto* value = static_cast<ClassStatArray*>(testUserdata(lua, index, classArrayType)))
            {
                const auto source = value->mArray(value->mClass.find());
                for (std::size_t i = 0; i < destination.size(); ++i)
                    destination[i] = i < source.size() ? source[i] : ESM::RefId();
            }
            else
            {
                if (!lua_istable(lua, index))
                    throw std::runtime_error("Expected a class stat array or table");
                const auto size = static_cast<std::size_t>(lua_objlen(lua, index));
                for (std::size_t i = 0; i < destination.size(); ++i)
                {
                    if (i < size)
                    {
                        lua_pushnumber(lua, static_cast<lua_Number>(i + 1));
                        lua_gettable(lua, index);
                        destination[i] = ESM::RefId::deserializeText(checkString(lua, -1));
                        lua_pop(lua, 1);
                    }
                    else
                        destination[i] = ESM::RefId();
                }
            }
        }

        int32_t getSpecialization(std::string_view id)
        {
            for (int32_t i = ESM::Class::Combat; i <= ESM::Class::Stealth; ++i)
            {
                if (ESM::Class::specializationIndexToLuaId[i] == id)
                    return i;
            }
            throw std::runtime_error("invalid specialization");
        }

        template <auto Member, bool Writable>
        void addStatArray(Types::RecordFields<ESM::Class, Writable>& record, const char* field)
        {
            if constexpr (Writable)
                record.template stackProperty<[](lua_State* lua, const MutableRecord<ESM::Class>& value) {
                    pushUserdata(lua, classArrayType,
                        ClassStatArray{
                            value, +[](ESM::Class& cls) -> std::span<ESM::RefId> { return cls.mData.*Member; } });
                },
                    [](lua_State* lua, MutableRecord<ESM::Class>& value, int index) {
                        readStatArray(lua, index, value.find().mData.*Member);
                    }>(field);
            else
                record.template stackProperty<[](lua_State* lua, const RecordValue<ESM::Class>& value) {
                    pushReadOnlyRefIdTable(lua, value.mRecord->mData.*Member);
                }>(field);
        }

        template <bool Writable>
        void addUserType(lua_State* lua)
        {
            if constexpr (Writable)
                registerClassArray(lua);
            Types::RecordFields<ESM::Class, Writable> record(lua, "ESM3_Class");
            record.idProperty(false);
            record.template field<&ESM::Class::mName>("name");
            record.template field<&ESM::Class::mDescription>("description");
            record.template field<&ESM::Class::mData, &ClassData::mIsPlayable>("isPlayable");
            record.template property<[](const ESM::Class& value) {
                return ESM::Class::specializationIndexToLuaId.at(value.mData.mSpecialization);
            },
                [](ESM::Class& value, lua_State* state, int index) {
                    value.mData.mSpecialization = getSpecialization(checkString(state, index));
                }>("specialization");
            addStatArray<&ClassData::mAttribute>(record, "attributes");
            addStatArray<&ClassData::mMajorSkills>(record, "majorSkills");
            addStatArray<&ClassData::mMinorSkills>(record, "minorSkills");
            record.finish();
        }
    }

    ESM::Class tableToClass(lua_State* lua, int index)
    {
        const Types::DraftTable draft(lua, index);
        auto value = draft.fromTemplate<ESM::Class>();
        draft.assign("name", value.mName);
        draft.assign("description", value.mDescription);
        if (const auto playable = draft.get<bool>("isPlayable"))
            value.mData.mIsPlayable = *playable;
        if (const auto specialization = draft.get<std::string>("specialization"))
            value.mData.mSpecialization = getSpecialization(*specialization);
        draft.withField(
            "attributes", [&](lua_State* state, int field) { readStatArray(state, field, value.mData.mAttribute); });
        draft.withField(
            "minorSkills", [&](lua_State* state, int field) { readStatArray(state, field, value.mData.mMinorSkills); });
        draft.withField(
            "majorSkills", [&](lua_State* state, int field) { readStatArray(state, field, value.mData.mMajorSkills); });
        return value;
    }

    void addMutableClassType(lua_State* lua)
    {
        addUserType<true>(lua);
    }

    void pushClassRecordBindings(lua_State* lua)
    {
        lua_newtable(lua);
        addRecordFunctionBinding<ESM::Class>(lua);
        addUserType<false>(lua);
        LuaUtil::wrapReadOnly(lua);
    }
}
