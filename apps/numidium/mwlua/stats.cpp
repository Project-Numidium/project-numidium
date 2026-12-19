#include "stats.hpp"
#include "nativefunction.hpp"

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>

#include <components/esm3/loadclas.hpp>
#include <components/lua/luastate.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/resource/resourcesystem.hpp>

#include "context.hpp"
#include "localscripts.hpp"
#include "luamanagerimp.hpp"

#include "../mwbase/environment.hpp"
#include "../mwmechanics/creaturestats.hpp"
#include "../mwmechanics/npcstats.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/esmstore.hpp"

#include "objectvariant.hpp"
#include "recordstore.hpp"
#include "types/nativerecord.hpp"

namespace
{
    using SelfObject = MWLua::SelfObject;
    using ObjectVariant = MWLua::ObjectVariant;
    using Index = const SelfObject::CachedStat::Index&;

    template <class T>
    auto addIndexedAccessor(auto index)
    {
        return [index](MWLua::Native::Value value) { return T::create(ObjectVariant(value.lua, value.index), index); };
    }

    template <class T, class G>
    void addProp(const MWLua::Context& context, MWLua::Native::Properties<T>& type, std::string_view prop, G getter)
    {
        type.add(
            prop, [=](const T& stat) { return stat.get(context, prop, getter); },
            [=](const T& stat, MWLua::Native::Value value) { stat.cache(context, prop, value); });
    }

    template <class G>
    MWLua::StatValue getValue(const MWLua::Context&, const ObjectVariant& obj, SelfObject::CachedStat::Setter setter,
        Index index, std::string_view prop, G getter)
    {
        if (obj.isSelfObject())
        {
            SelfObject* self = obj.asSelfObject();
            if (auto value = self->getCachedStat({ setter, index, prop }))
                return *value;
        }
        return static_cast<double>(getter(obj.ptr()));
    }

    struct MutableMagicSchool
    {
        MWLua::MutableRecord<ESM::Skill> mSkill;

        ESM::MagicSchool& find() { return mSkill.find().mSchool.value(); }

        const ESM::MagicSchool& find() const { return mSkill.find().mSchool.value(); }
    };

    struct MutableSkillGain
    {
        MWLua::MutableRecord<ESM::Skill> mSkill;

        std::array<float, 4>& find() { return mSkill.find().mData.mUseValue; }

        const std::array<float, 4>& find() const { return mSkill.find().mData.mUseValue; }
    };
}

namespace MWLua
{
    namespace
    {
        static void setCreatureValue(Index, std::string_view prop, const MWWorld::Ptr& ptr, const Native::Value& value)
        {
            auto& stats = ptr.getClass().getCreatureStats(ptr);
            if (prop == "current")
                stats.setLevel(value.as<int>());
        }

        static void setNpcValue(Index index, std::string_view prop, const MWWorld::Ptr& ptr, const Native::Value& value)
        {
            auto& stats = ptr.getClass().getNpcStats(ptr);
            if (prop == "progress")
                stats.setLevelProgress(value.as<int>());
            else if (prop == "skillIncreasesForAttribute")
                stats.setSkillIncreasesForAttribute(std::get<ESM::RefId>(index), value.as<int>());
            else if (prop == "skillIncreasesForSpecialization")
                stats.setSkillIncreasesForSpecialization(
                    static_cast<ESM::Class::Specialization>(std::get<int>(index)), value.as<int>());
        }

        class SkillIncreasesForAttributeStats
        {
            ObjectVariant mObject;

        public:
            SkillIncreasesForAttributeStats(ObjectVariant object)
                : mObject(std::move(object))
            {
            }

            StatValue get(const Context& context, ESM::RefId attributeId) const
            {
                if (!mObject.ptr().getClass().isNpc())
                    return {};

                return getValue(context, mObject, &setNpcValue, attributeId, "skillIncreasesForAttribute",
                    [attributeId](const MWWorld::Ptr& ptr) {
                        return ptr.getClass().getNpcStats(ptr).getSkillIncreasesForAttribute(attributeId);
                    });
            }

            void set(const Context& context, ESM::RefId attributeId, const Native::Value& value) const
            {
                const auto& ptr = mObject.ptr();
                if (!ptr.getClass().isNpc())
                    return;

                SelfObject* obj = mObject.asSelfObject();
                obj->cacheStat(*context.mLuaManager,
                    SelfObject::CachedStat{ &setNpcValue, attributeId, "skillIncreasesForAttribute" }, value);
            }
        };

        class SkillIncreasesForSpecializationStats
        {
            ObjectVariant mObject;

        public:
            SkillIncreasesForSpecializationStats(ObjectVariant object)
                : mObject(std::move(object))
            {
            }

            StatValue get(const Context& context, int specialization) const
            {
                if (!mObject.ptr().getClass().isNpc())
                    return {};

                return getValue(context, mObject, &setNpcValue, specialization, "skillIncreasesForSpecialization",
                    [specialization](const MWWorld::Ptr& ptr) {
                        return ptr.getClass().getNpcStats(ptr).getSkillIncreasesForSpecialization(
                            static_cast<ESM::Class::Specialization>(specialization));
                    });
            }

            void set(const Context& context, int specialization, const Native::Value& value) const
            {
                const auto& ptr = mObject.ptr();
                if (!ptr.getClass().isNpc())
                    return;

                SelfObject* obj = mObject.asSelfObject();
                obj->cacheStat(*context.mLuaManager,
                    SelfObject::CachedStat{ &setNpcValue, specialization, "skillIncreasesForSpecialization" }, value);
            }
        };

        class LevelStat
        {
            ObjectVariant mObject;

            LevelStat(ObjectVariant object)
                : mObject(std::move(object))
            {
            }

        public:
            StatValue getCurrent(const Context& context) const
            {
                return getValue(context, mObject, &setCreatureValue, std::monostate{}, "current",
                    [](const MWWorld::Ptr& ptr) { return ptr.getClass().getCreatureStats(ptr).getLevel(); });
            }

            void setCurrent(const Context& context, const Native::Value& value) const
            {
                SelfObject* obj = mObject.asSelfObject();
                obj->cacheStat(*context.mLuaManager,
                    SelfObject::CachedStat{ &setCreatureValue, std::monostate{}, "current" }, value);
            }

            StatValue getProgress(const Context& context) const
            {
                if (!mObject.ptr().getClass().isNpc())
                    return {};

                return getValue(context, mObject, &setNpcValue, std::monostate{}, "progress",
                    [](const MWWorld::Ptr& ptr) { return ptr.getClass().getNpcStats(ptr).getLevelProgress(); });
            }

            void setProgress(const Context& context, const Native::Value& value) const
            {
                const auto& ptr = mObject.ptr();
                if (!ptr.getClass().isNpc())
                    return;

                SelfObject* obj = mObject.asSelfObject();
                obj->cacheStat(
                    *context.mLuaManager, SelfObject::CachedStat{ &setNpcValue, std::monostate{}, "progress" }, value);
            }

            SkillIncreasesForAttributeStats getSkillIncreasesForAttributeStats() const
            {
                return SkillIncreasesForAttributeStats{ mObject };
            }

            SkillIncreasesForSpecializationStats getSkillIncreasesForSpecializationStats() const
            {
                return SkillIncreasesForSpecializationStats{ mObject };
            }

            static std::optional<LevelStat> create(ObjectVariant object, Index)
            {
                if (!object.ptr().getClass().isActor())
                    return {};
                return LevelStat{ std::move(object) };
            }
        };

        class DynamicStat
        {
            ObjectVariant mObject;
            int mIndex;

            DynamicStat(ObjectVariant object, int index)
                : mObject(std::move(object))
                , mIndex(index)
            {
            }

        public:
            template <class G>
            StatValue get(const Context& context, std::string_view prop, G getter) const
            {
                return getValue(
                    context, mObject, &DynamicStat::setValue, mIndex, prop, [this, getter](const MWWorld::Ptr& ptr) {
                        return (ptr.getClass().getCreatureStats(ptr).getDynamic(mIndex).*getter)();
                    });
            }

            static std::optional<DynamicStat> create(ObjectVariant object, Index i)
            {
                if (!object.ptr().getClass().isActor())
                    return {};
                int index = std::get<int>(i);
                return DynamicStat{ std::move(object), index };
            }

            void cache(const Context& context, std::string_view prop, const Native::Value& value) const
            {
                SelfObject* obj = mObject.asSelfObject();
                obj->cacheStat(
                    *context.mLuaManager, SelfObject::CachedStat{ &DynamicStat::setValue, mIndex, prop }, value);
            }

            static void setValue(Index i, std::string_view prop, const MWWorld::Ptr& ptr, const Native::Value& value)
            {
                int index = std::get<int>(i);
                auto& stats = ptr.getClass().getCreatureStats(ptr);
                auto stat = stats.getDynamic(index);
                float floatValue = value.as<float>();
                if (prop == "base")
                    stat.setBase(floatValue);
                else if (prop == "current")
                    stat.setCurrent(floatValue, true, true);
                else if (prop == "modifier")
                    stat.setModifier(floatValue);
                stats.setDynamic(index, stat);
            }
        };

        class AttributeStat
        {
            ObjectVariant mObject;
            ESM::RefId mId;

            AttributeStat(ObjectVariant object, ESM::RefId id)
                : mObject(std::move(object))
                , mId(id)
            {
            }

        public:
            template <class G>
            StatValue get(const Context& context, std::string_view prop, G getter) const
            {
                return getValue(
                    context, mObject, &AttributeStat::setValue, mId, prop, [this, getter](const MWWorld::Ptr& ptr) {
                        return (ptr.getClass().getCreatureStats(ptr).getAttribute(mId).*getter)();
                    });
            }

            float getModified(const Context& context) const
            {
                auto base = static_cast<float>(get(context, "base", &MWMechanics::AttributeValue::getBase).number());
                auto damage
                    = static_cast<float>(get(context, "damage", &MWMechanics::AttributeValue::getDamage).number());
                auto modifier
                    = static_cast<float>(get(context, "modifier", &MWMechanics::AttributeValue::getModifier).number());
                return std::max(0.f, base - damage + modifier); // Should match AttributeValue::getModified
            }

            static std::optional<AttributeStat> create(ObjectVariant object, Index i)
            {
                if (!object.ptr().getClass().isActor())
                    return {};
                ESM::RefId id = std::get<ESM::RefId>(i);
                return AttributeStat{ std::move(object), id };
            }

            void cache(const Context& context, std::string_view prop, const Native::Value& value) const
            {
                SelfObject* obj = mObject.asSelfObject();
                obj->cacheStat(
                    *context.mLuaManager, SelfObject::CachedStat{ &AttributeStat::setValue, mId, prop }, value);
            }

            static void setValue(Index i, std::string_view prop, const MWWorld::Ptr& ptr, const Native::Value& value)
            {
                ESM::RefId id = std::get<ESM::RefId>(i);
                auto& stats = ptr.getClass().getCreatureStats(ptr);
                auto stat = stats.getAttribute(id);
                float floatValue = value.as<float>();
                if (prop == "base")
                    stat.setBase(floatValue);
                else if (prop == "damage")
                {
                    stat.restore(stat.getDamage());
                    stat.damage(floatValue);
                }
                else if (prop == "modifier")
                    stat.setModifier(floatValue);
                stats.setAttribute(id, stat);
            }
        };

        class SkillStat
        {
            ObjectVariant mObject;
            ESM::RefId mId;

            SkillStat(ObjectVariant object, ESM::RefId id)
                : mObject(std::move(object))
                , mId(id)
            {
            }

            static float getProgress(const MWWorld::Ptr& ptr, ESM::RefId id, const MWMechanics::SkillValue& stat)
            {
                float progress = stat.getProgress();
                if (progress != 0.f)
                    progress /= getMaxProgress(ptr, id, stat);
                return progress;
            }

            static float getMaxProgress(const MWWorld::Ptr& ptr, ESM::RefId id, const MWMechanics::SkillValue& stat)
            {
                const auto& store = *MWBase::Environment::get().getESMStore();
                const auto cl = store.get<ESM::Class>().find(ptr.get<ESM::NPC>()->mBase->mClass);
                return ptr.getClass().getNpcStats(ptr).getSkillProgressRequirement(id, *cl);
            }

        public:
            template <class G>
            StatValue get(const Context& context, std::string_view prop, G getter) const
            {
                return getValue(
                    context, mObject, &SkillStat::setValue, mId, prop, [this, getter](const MWWorld::Ptr& ptr) {
                        return (ptr.getClass().getNpcStats(ptr).getSkill(mId).*getter)();
                    });
            }

            float getModified(const Context& context) const
            {
                auto base = static_cast<float>(get(context, "base", &MWMechanics::SkillValue::getBase).number());
                auto damage = static_cast<float>(get(context, "damage", &MWMechanics::SkillValue::getDamage).number());
                auto modifier
                    = static_cast<float>(get(context, "modifier", &MWMechanics::SkillValue::getModifier).number());
                return std::max(0.f, base - damage + modifier); // Should match SkillValue::getModified
            }

            StatValue getProgress(const Context& context) const
            {
                return getValue(
                    context, mObject, &SkillStat::setValue, mId, "progress", [this](const MWWorld::Ptr& ptr) {
                        return getProgress(ptr, mId, ptr.getClass().getNpcStats(ptr).getSkill(mId));
                    });
            }

            static std::optional<SkillStat> create(ObjectVariant object, Index index)
            {
                if (!object.ptr().getClass().isNpc())
                    return {};
                ESM::RefId id = std::get<ESM::RefId>(index);
                return SkillStat{ std::move(object), id };
            }

            void cache(const Context& context, std::string_view prop, const Native::Value& value) const
            {
                SelfObject* obj = mObject.asSelfObject();
                obj->cacheStat(*context.mLuaManager, SelfObject::CachedStat{ &SkillStat::setValue, mId, prop }, value);
            }

            static void setValue(
                Index index, std::string_view prop, const MWWorld::Ptr& ptr, const Native::Value& value)
            {
                ESM::RefId id = std::get<ESM::RefId>(index);
                auto& stats = ptr.getClass().getNpcStats(ptr);
                auto stat = stats.getSkill(id);
                float floatValue = value.as<float>();
                if (prop == "base")
                    stat.setBase(floatValue);
                else if (prop == "damage")
                {
                    stat.restore(stat.getDamage());
                    stat.damage(floatValue);
                }
                else if (prop == "modifier")
                    stat.setModifier(floatValue);
                else if (prop == "progress")
                    stat.setProgress(floatValue * getMaxProgress(ptr, id, stat));
                stats.setSkill(id, stat);
            }
        };

        class AIStat
        {
            ObjectVariant mObject;
            MWMechanics::AiSetting mIndex;

            AIStat(ObjectVariant object, MWMechanics::AiSetting index)
                : mObject(std::move(object))
                , mIndex(index)
            {
            }

        public:
            template <class G>
            StatValue get(const Context& context, std::string_view prop, G getter) const
            {
                return getValue(context, mObject, &AIStat::setValue, static_cast<int>(mIndex), prop,
                    [this, getter](const MWWorld::Ptr& ptr) {
                        return (ptr.getClass().getCreatureStats(ptr).getAiSetting(mIndex).*getter)();
                    });
            }

            int getModified(const Context& context) const
            {
                auto base = static_cast<int>(get(context, "base", &MWMechanics::Stat<int>::getBase).number());
                auto modifier
                    = static_cast<int>(get(context, "modifier", &MWMechanics::Stat<int>::getModifier).number());
                return std::max(0, base + modifier);
            }

            static std::optional<AIStat> create(ObjectVariant object, MWMechanics::AiSetting index)
            {
                if (!object.ptr().getClass().isActor())
                    return {};
                return AIStat{ std::move(object), index };
            }

            void cache(const Context& context, std::string_view prop, const Native::Value& value) const
            {
                SelfObject* obj = mObject.asSelfObject();
                obj->cacheStat(*context.mLuaManager,
                    SelfObject::CachedStat{ &AIStat::setValue, static_cast<int>(mIndex), prop }, value);
            }

            static void setValue(Index i, std::string_view prop, const MWWorld::Ptr& ptr, const Native::Value& value)
            {
                auto index = static_cast<MWMechanics::AiSetting>(std::get<int>(i));
                auto& stats = ptr.getClass().getCreatureStats(ptr);
                auto stat = stats.getAiSetting(index);
                int intValue = value.as<int>();
                if (prop == "base")
                    stat.setBase(intValue);
                else if (prop == "modifier")
                    stat.setModifier(intValue);
                stats.setAiSetting(index, stat);
            }
        };

        class ReputationStat
        {
            ObjectVariant mObject;

            ReputationStat(ObjectVariant object)
                : mObject(std::move(object))
            {
            }

        public:
            StatValue get(const Context& context, const std::string_view prop) const
            {
                return getValue(context, mObject, &ReputationStat::setValue, std::monostate{}, prop,
                    [](const MWWorld::Ptr& ptr) { return ptr.getClass().getNpcStats(ptr).getReputation(); });
            }

            static std::optional<ReputationStat> create(ObjectVariant object)
            {
                if (!object.ptr().getClass().isNpc())
                    return {};

                return ReputationStat{ std::move(object) };
            }

            void cache(const Context& context, const std::string_view prop, const Native::Value& value) const
            {
                SelfObject* obj = mObject.asSelfObject();
                obj->cacheStat(*context.mLuaManager,
                    SelfObject::CachedStat{ &ReputationStat::setValue, std::monostate{}, prop }, value);
            }

            static void setValue(Index i, std::string_view prop, const MWWorld::Ptr& ptr, const Native::Value& value)
            {
                MWMechanics::NpcStats& stats = ptr.getClass().getNpcStats(ptr);
                int intValue = value.as<int>();
                stats.setReputation(intValue);
            }
        };

        template <bool Writable>
        void addAttributeType(lua_State* lua)
        {
            Types::RecordFields<ESM::Attribute, Writable> record(lua, "ESM3_Attribute");
            record.idProperty(false);
            record.template field<&ESM::Attribute::mName>("name");
            record.template field<&ESM::Attribute::mDescription>("description");
            record.icon();
            record.template field<&ESM::Attribute::mWerewolfValue>("werewolfValue");
            record.finish();
        }

        constexpr char skillGainType[] = "ESM3_MutableSkillGain";

        template <bool Writable>
        void addSchoolType(lua_State* lua)
        {
            using Payload = std::conditional_t<Writable, MutableMagicSchool, RecordValue<ESM::MagicSchool>>;
            Types::RecordFields<ESM::MagicSchool, Writable, Payload> record(lua, "ESM3_MagicSchool");
            record.template field<&ESM::MagicSchool::mName>("name");
            record.template field<&ESM::MagicSchool::mAreaSound>("areaSound");
            record.template field<&ESM::MagicSchool::mBoltSound>("boltSound");
            record.template field<&ESM::MagicSchool::mCastSound>("castSound");
            record.template field<&ESM::MagicSchool::mFailureSound>("failureSound");
            record.template field<&ESM::MagicSchool::mHitSound>("hitSound");
            record.template field<&ESM::MagicSchool::mAutoCalcMax>("autoCalcMax");
            record.finish();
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

        void setSchoolFromTable(ESM::Skill& skill, lua_State* lua, int index)
        {
            if (lua_isnil(lua, index))
                skill.mSchool.reset();
            else if (const auto* other
                = static_cast<const MutableMagicSchool*>(testUserdata(lua, index, typeid(MutableMagicSchool).name())))
                skill.mSchool = other->find();
            else
            {
                const Types::DraftTable table(lua, index);
                ESM::MagicSchool& school = skill.mSchool.emplace();
                table.assign("name", school.mName);
                table.assign("areaSound", school.mAreaSound);
                table.assign("boltSound", school.mBoltSound);
                table.assign("castSound", school.mCastSound);
                table.assign("failureSound", school.mFailureSound);
                table.assign("hitSound", school.mHitSound);
                table.assign("autoCalcMax", school.mAutoCalcMax);
            }
        }

        void setSkillGainFromTable(ESM::Skill& skill, lua_State* lua, int index)
        {
            auto& values = skill.mData.mUseValue;
            if (lua_isnil(lua, index))
                values.fill(0.f);
            else if (const auto* other = static_cast<const MutableSkillGain*>(testUserdata(lua, index, skillGainType)))
                values = other->find();
            else
            {
                if (!lua_istable(lua, index))
                    throw std::runtime_error("Expected a skill gain table");
                const size_t length = lua_objlen(lua, index);
                values.fill(0.f);
                for (size_t i = 0; i < values.size() && i < length; ++i)
                {
                    lua_pushinteger(lua, static_cast<int>(LuaUtil::toLuaIndex(i)));
                    lua_gettable(lua, index);
                    values[i] = Types::readFinite<float>(lua, -1);
                    lua_pop(lua, 1);
                }
            }
        }

        void addSkillGainType(lua_State* lua)
        {
            using namespace LuaUtil::Binding;
            luaL_newmetatable(lua, skillGainType);
            setFunction<+[](lua_State* state) -> int {
                const auto& values = static_cast<MutableSkillGain*>(luaL_checkudata(state, 1, skillGainType))->find();
                lua_pushinteger(state, static_cast<int>(values.size()));
                return 1;
            }>(lua, "__len");
            setFunction<+[](lua_State* state) -> int {
                const auto& values = static_cast<MutableSkillGain*>(luaL_checkudata(state, 1, skillGainType))->find();
                const int index = checkInteger<int>(state, 2);
                if (index < 1 || static_cast<size_t>(index) > values.size())
                    lua_pushnil(state);
                else
                    lua_pushnumber(state, values[static_cast<size_t>(index - 1)]);
                return 1;
            }>(lua, "__index");
            setFunction<+[](lua_State* state) -> int {
                auto& values = static_cast<MutableSkillGain*>(luaL_checkudata(state, 1, skillGainType))->find();
                const int index = checkInteger<int>(state, 2);
                if (index < 1 || static_cast<size_t>(index) > values.size())
                    throw std::runtime_error("index out of range");
                values[static_cast<size_t>(index - 1)] = Types::readFinite<float>(state, 3);
                return 0;
            }>(lua, "__newindex");
            Types::finishArrayView(lua);
        }

        template <bool Writable>
        void addSkillType(lua_State* lua)
        {
            using namespace LuaUtil::Binding;
            Types::RecordFields<ESM::Skill, Writable> record(lua, "ESM3_Skill");
            record.idProperty(false);
            record.template field<&ESM::Skill::mName>("name");
            record.template field<&ESM::Skill::mDescription>("description");
            record.icon();
            record.template field<&ESM::Skill::mWerewolfValue>("werewolfValue");
            record.template field<&ESM::Skill::mData, &ESM::Skill::SKDTstruct::mAttribute>("attribute");
            record.template property<[](const ESM::Skill& value) {
                return ESM::Class::specializationIndexToLuaId.at(value.mData.mSpecialization);
            },
                [](ESM::Skill& value, lua_State* state, int index) {
                    value.mData.mSpecialization = getSpecialization(checkString(state, index));
                }>("specialization");
            if constexpr (Writable)
            {
                record.template stackProperty<[](lua_State* state, const MutableRecord<ESM::Skill>& value) {
                    if (value.find().mSchool)
                        pushUserdata(state, typeid(MutableMagicSchool).name(), MutableMagicSchool{ value });
                    else
                        lua_pushnil(state);
                },
                    [](lua_State* state, MutableRecord<ESM::Skill>& value, int index) {
                        setSchoolFromTable(value.find(), state, index);
                    }>("school");
                record.template stackProperty<[](lua_State* state, const MutableRecord<ESM::Skill>& value) {
                    pushUserdata(state, skillGainType, MutableSkillGain{ value });
                },
                    [](lua_State* state, MutableRecord<ESM::Skill>& value, int index) {
                        setSkillGainFromTable(value.find(), state, index);
                    }>("skillGain");
                addSkillGainType(lua);
            }
            else
            {
                record.template stackProperty<[](lua_State* state, const RecordValue<ESM::Skill>& value) {
                    const auto& school = value.mRecord->mSchool;
                    pushNativeRecord(state, school ? &*school : nullptr);
                }>("school");
                record.template stackProperty<[](lua_State* state, const RecordValue<ESM::Skill>& value) {
                    const auto& gains = value.mRecord->mData.mUseValue;
                    lua_createtable(state, static_cast<int>(gains.size()), 0);
                    int slot = 1;
                    for (float gain : gains)
                    {
                        lua_pushnumber(state, gain);
                        lua_rawseti(state, -2, slot++);
                    }
                }>("skillGain");
            }
            record.finish();
            addSchoolType<Writable>(lua);
        }
    }
}

template <>
inline constexpr bool MWLua::Native::isUserdata<MWLua::SkillIncreasesForAttributeStats> = true;
template <>
inline constexpr bool MWLua::Native::isUserdata<MWLua::SkillIncreasesForSpecializationStats> = true;
template <>
inline constexpr bool MWLua::Native::isUserdata<MWLua::LevelStat> = true;
template <>
inline constexpr bool MWLua::Native::isUserdata<MWLua::DynamicStat> = true;
template <>
inline constexpr bool MWLua::Native::isUserdata<MWLua::AttributeStat> = true;
template <>
inline constexpr bool MWLua::Native::isUserdata<MWLua::SkillStat> = true;
template <>
inline constexpr bool MWLua::Native::isUserdata<MWLua::AIStat> = true;
template <>
inline constexpr bool MWLua::Native::isUserdata<MWLua::ReputationStat> = true;

namespace MWLua
{
    void addActorStatsBindings(lua_State* lua, const Context& context)
    {
        using namespace LuaUtil::Binding;
        lua_newtable(lua);

        {
            Native::Properties<SkillIncreasesForAttributeStats> properties(lua);
            for (const auto& attribute : MWBase::Environment::get().getESMStore()->get<ESM::Attribute>())
                properties.add(
                    attribute.mId.serializeText(),
                    [context, id = attribute.mId](
                        const SkillIncreasesForAttributeStats& stat) { return stat.get(context, id); },
                    [context, id = attribute.mId](const SkillIncreasesForAttributeStats& stat, Native::Value value) {
                        stat.set(context, id, value);
                    });
            properties.finish();
        }
        {
            Native::Properties<SkillIncreasesForSpecializationStats> properties(lua);
            for (int i = 0; i < 3; ++i)
                properties.add(
                    ESM::Class::specializationIndexToLuaId.at(i),
                    [context, i](const SkillIncreasesForSpecializationStats& stat) { return stat.get(context, i); },
                    [context, i](const SkillIncreasesForSpecializationStats& stat, Native::Value value) {
                        stat.set(context, i, value);
                    });
            properties.finish();
        }
        {
            Native::Properties<LevelStat> properties(lua);
            properties.add(
                "current", [context](const LevelStat& stat) { return stat.getCurrent(context); },
                [context](const LevelStat& stat, Native::Value value) { stat.setCurrent(context, value); });
            properties.add(
                "progress", [context](const LevelStat& stat) { return stat.getProgress(context); },
                [context](const LevelStat& stat, Native::Value value) { stat.setProgress(context, value); });
            properties.add("skillIncreasesForAttribute",
                [](const LevelStat& stat) { return stat.getSkillIncreasesForAttributeStats(); });
            properties.add("skillIncreasesForSpecialization",
                [](const LevelStat& stat) { return stat.getSkillIncreasesForSpecializationStats(); });
            properties.finish();
        }
        Native::bind(lua, "level", addIndexedAccessor<LevelStat>(0));

        {
            Native::Properties<DynamicStat> properties(lua);
            addProp(context, properties, "base", &MWMechanics::DynamicStat<float>::getBase);
            addProp(context, properties, "current", &MWMechanics::DynamicStat<float>::getCurrent);
            addProp(context, properties, "modifier", &MWMechanics::DynamicStat<float>::getModifier);
            properties.finish();
        }
        lua_newtable(lua);
        Native::bind(lua, "health", addIndexedAccessor<DynamicStat>(0));
        Native::bind(lua, "magicka", addIndexedAccessor<DynamicStat>(1));
        Native::bind(lua, "fatigue", addIndexedAccessor<DynamicStat>(2));
        LuaUtil::wrapReadOnly(lua);
        lua_setfield(lua, -2, "dynamic");

        {
            Native::Properties<AttributeStat> properties(lua);
            addProp(context, properties, "base", &MWMechanics::AttributeValue::getBase);
            addProp(context, properties, "damage", &MWMechanics::AttributeValue::getDamage);
            properties.add("modified", [context](const AttributeStat& stat) { return stat.getModified(context); });
            addProp(context, properties, "modifier", &MWMechanics::AttributeValue::getModifier);
            properties.finish();
        }
        lua_newtable(lua);
        for (const auto& attribute : MWBase::Environment::get().getESMStore()->get<ESM::Attribute>())
            Native::bind(lua, ESM::RefId(attribute.mId).serializeText().c_str(),
                addIndexedAccessor<AttributeStat>(attribute.mId));
        LuaUtil::wrapReadOnly(lua);
        lua_setfield(lua, -2, "attributes");

        {
            Native::Properties<AIStat> properties(lua);
            addProp(context, properties, "base", &MWMechanics::Stat<int>::getBase);
            addProp(context, properties, "modifier", &MWMechanics::Stat<int>::getModifier);
            properties.add("modified", [context](const AIStat& stat) { return stat.getModified(context); });
            properties.finish();
        }
        lua_newtable(lua);
        Native::bind(lua, "alarm", addIndexedAccessor<AIStat>(MWMechanics::AiSetting::Alarm));
        Native::bind(lua, "fight", addIndexedAccessor<AIStat>(MWMechanics::AiSetting::Fight));
        Native::bind(lua, "flee", addIndexedAccessor<AIStat>(MWMechanics::AiSetting::Flee));
        Native::bind(lua, "hello", addIndexedAccessor<AIStat>(MWMechanics::AiSetting::Hello));
        LuaUtil::wrapReadOnly(lua);
        lua_setfield(lua, -2, "ai");

        LuaUtil::wrapReadOnly(lua);
        lua_setfield(lua, -2, "stats");
    }

    void addNpcStatsBindings(lua_State* lua, const Context& context)
    {
        const int npcTable = lua_gettop(lua);
        lua_newtable(lua);
        lua_newtable(lua);
        lua_getfield(lua, npcTable, "baseType");
        lua_getfield(lua, -1, "stats");
        lua_remove(lua, -2);
        lua_setfield(lua, -2, "__index");
        lua_setmetatable(lua, -2);

        {
            Native::Properties<SkillStat> properties(lua);
            addProp(context, properties, "base", &MWMechanics::SkillValue::getBase);
            addProp(context, properties, "damage", &MWMechanics::SkillValue::getDamage);
            properties.add("modified", [context](const SkillStat& stat) { return stat.getModified(context); });
            addProp(context, properties, "modifier", &MWMechanics::SkillValue::getModifier);
            properties.add(
                "progress", [context](const SkillStat& stat) { return stat.getProgress(context); },
                [context](const SkillStat& stat, Native::Value value) { stat.cache(context, "progress", value); });
            properties.finish();
        }
        lua_newtable(lua);
        for (const auto& skill : MWBase::Environment::get().getESMStore()->get<ESM::Skill>())
            Native::bind(lua, ESM::RefId(skill.mId).serializeText().c_str(), addIndexedAccessor<SkillStat>(skill.mId));
        LuaUtil::wrapReadOnly(lua);
        lua_setfield(lua, -2, "skills");

        {
            Native::Properties<ReputationStat> properties(lua);
            properties.add(
                "current", [context](const ReputationStat& stat) { return stat.get(context, "current"); },
                [context](const ReputationStat& stat, Native::Value value) { stat.cache(context, "current", value); });
            properties.finish();
        }
        Native::bind(lua, "reputation",
            [](Native::Value value) { return ReputationStat::create(ObjectVariant(value.lua, value.index)); });
        LuaUtil::wrapReadOnly(lua);
        lua_setfield(lua, -2, "stats");
    }

    void pushCoreStatsBindings(lua_State* lua)
    {
        auto addStore = [lua]<class T>(const char* name) {
            lua_newtable(lua);
            addRecordFunctionBinding<T>(lua);
            LuaUtil::wrapReadOnly(lua);
            lua_getmetatable(lua, -1);
            Native::bind(lua, "__tostring", [] { return T::getRecordType(); });
            lua_pop(lua, 1);
            lua_setfield(lua, -2, name);
        };

        lua_newtable(lua);
        addStore.operator()<ESM::Attribute>("Attribute");
        addAttributeType<false>(lua);
        addStore.operator()<ESM::Skill>("Skill");
        addSkillType<false>(lua);
        LuaUtil::wrapReadOnly(lua);
    }

    ESM::Attribute tableToAttribute(lua_State* lua, int index)
    {
        const Types::DraftTable draft(lua, index);
        auto value = draft.fromTemplate<ESM::Attribute>();
        draft.assign("description", value.mDescription);
        draft.assign("icon", value.mIcon);
        draft.assign("name", value.mName);
        draft.assign("werewolfValue", value.mWerewolfValue);
        return value;
    }

    void addMutableAttributeType(lua_State* lua)
    {
        addAttributeType<true>(lua);
    }

    ESM::Skill tableToSkill(lua_State* lua, int index)
    {
        const Types::DraftTable draft(lua, index);
        auto skill = draft.fromTemplate<ESM::Skill>();
        draft.assign("description", skill.mDescription);
        draft.assign("name", skill.mName);
        draft.assign("icon", skill.mIcon);
        draft.assign("werewolfValue", skill.mWerewolfValue);
        draft.assign("attribute", skill.mData.mAttribute);
        if (const auto specialization = draft.get<std::string_view>("specialization"))
            skill.mData.mSpecialization = getSpecialization(*specialization);
        draft.withField("school", [&](lua_State* state, int field) { setSchoolFromTable(skill, state, field); });
        draft.withField("skillGain", [&](lua_State* state, int field) { setSkillGainFromTable(skill, state, field); });
        return skill;
    }

    void addMutableSkillType(lua_State* lua)
    {
        addSkillType<true>(lua);
    }
}
