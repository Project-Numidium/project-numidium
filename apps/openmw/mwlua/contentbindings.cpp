#include "contentbindings.hpp"
#include "nativefunction.hpp"

#include <limits>

#include <components/esm3/loadacti.hpp>
#include <components/esm3/loadalch.hpp>
#include <components/esm3/loadappa.hpp>
#include <components/esm3/loadbook.hpp>
#include <components/esm3/loadclas.hpp>
#include <components/esm3/loaddoor.hpp>
#include <components/esm3/loadench.hpp>
#include <components/esm3/loadfact.hpp>
#include <components/esm3/loadingr.hpp>
#include <components/esm3/loadlevlist.hpp>
#include <components/esm3/loadligh.hpp>
#include <components/esm3/loadlock.hpp>
#include <components/esm3/loadmisc.hpp>
#include <components/esm3/loadprob.hpp>
#include <components/esm3/loadrace.hpp>
#include <components/esm3/loadrepa.hpp>
#include <components/esm3/loadsoun.hpp>
#include <components/esm3/loadspel.hpp>
#include <components/esm3/loadstat.hpp>
#include <components/fallback/fallback.hpp>
#include <components/lua/util.hpp>

#include "classbindings.hpp"
#include "collectionbindings.hpp"
#include "context.hpp"
#include "factionbindings.hpp"
#include "magictypebindings.hpp"
#include "racebindings.hpp"
#include "recordvalue.hpp"
#include "soundbindings.hpp"
#include "stats.hpp"
#include "types/types.hpp"
#include "weatherbindings.hpp"

#include "../mwbase/environment.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/weather.hpp"

namespace
{
    template <class T>
    using TableToRecord = T (*)(lua_State*, int);

    template <class T>
    struct MutableStore
    {
        MWWorld::Store<T>& mStore;
        TableToRecord<T> mParse = nullptr;
    };

    template <>
    struct MutableStore<MWWorld::Weather>
    {
        MWWorld::WeatherStore& mStore;
        TableToRecord<MWWorld::Weather> mParse = nullptr;
    };

    ESM::RefId validateId(std::string_view value)
    {
        if (value.empty())
            throw std::runtime_error("ID cannot be empty");
        if (auto id = ESM::StringRefId::deserializeExisting(value))
            return *id;
        // Check if this ID would be interpreted as something other than a StringRefId
        ESM::RefId id = ESM::RefId::deserializeText(value);
        if (!id.empty())
            throw std::runtime_error("Non-string ID not allowed");
        return ESM::RefId::stringRefId(value);
    }
}

namespace MWLua
{
    namespace
    {
        template <class T>
        void pushVariant(lua_State* lua, const T* record)
        {
            if (record == nullptr)
                lua_pushnil(lua);
            else if constexpr (std::is_same_v<T, ESM::Global>)
                lua_pushnumber(lua, record->mValue.getFloat());
            else
            {
                switch (record->mValue.getType())
                {
                    case ESM::VT_None:
                        lua_pushliteral(lua, "");
                        break;
                    case ESM::VT_String:
                        LuaUtil::Binding::pushString(lua, record->mValue.getString());
                        break;
                    case ESM::VT_Int:
                        lua_pushinteger(lua, record->mValue.getInteger());
                        break;
                    default:
                        lua_pushnumber(lua, record->mValue.getFloat());
                        break;
                }
            }
        }

        template <class T>
        int writeVariant(lua_State* lua)
        {
            using namespace LuaUtil::Binding;
            auto& store
                = static_cast<MutableStore<T>*>(luaL_checkudata(lua, 1, typeid(MutableStore<T>).name()))->mStore;
            const auto id = validateId(checkString(lua, 2));
            if (lua_isnil(lua, 3))
            {
                store.eraseStatic(id);
                return 0;
            }

            T record;
            const T* previous = store.search(id);
            if (previous)
                record = *previous;
            else
            {
                record.blank();
                record.mId = id;
            }

            if constexpr (std::is_same_v<T, ESM::GameSetting>)
            {
                if (lua_type(lua, 3) == LUA_TSTRING)
                {
                    record.mValue.setType(ESM::VT_String);
                    record.mValue.setString(std::string(checkString(lua, 3)));
                    store.insertStatic(record);
                    return 0;
                }
            }

            const auto number = checkNumber(lua, 3);
            const auto floatValue = static_cast<float>(number);
            const double value = std::is_same_v<T, ESM::Global> ? floatValue : number;
            bool preferFloat = previous && previous->mValue.getType() == ESM::VT_Float;
            if constexpr (std::is_same_v<T, ESM::GameSetting>)
                preferFloat = (previous ? preferFloat : id.startsWith("f")) && floatValue == value;
            if (!preferFloat && value >= std::numeric_limits<int32_t>::min()
                && value <= std::numeric_limits<int32_t>::max() && std::trunc(value) == value)
            {
                record.mValue.setType(std::is_same_v<T, ESM::Global> ? ESM::VT_Long : ESM::VT_Int);
                record.mValue.setInteger(static_cast<int32_t>(value));
            }
            else
            {
                record.mValue.setType(ESM::VT_Float);
                record.mValue.setFloat(floatValue);
            }
            store.insertStatic(record);
            return 0;
        }

        template <class T>
        void pushVariantStore(lua_State* lua, MWWorld::Store<T>& store)
        {
            using namespace LuaUtil::Binding;
            using View = MutableStore<T>;
            const char* type = typeid(View).name();
            if (luaL_newmetatable(lua, type))
            {
                setFunction<+[](lua_State* state) -> int {
                    const auto& value
                        = static_cast<const View*>(luaL_checkudata(state, 1, typeid(View).name()))->mStore;
                    lua_pushnumber(state, static_cast<lua_Number>(value.getSize()));
                    return 1;
                }>(lua, "__len");
                setFunction<+[](lua_State* state) -> int {
                    const auto& value
                        = static_cast<const View*>(luaL_checkudata(state, 1, typeid(View).name()))->mStore;
                    pushVariant(state, findRecord(state, 2, value));
                    return 1;
                }>(lua, "__index");
                setFunction<writeVariant<T>>(lua, "__newindex");
                lua_getglobal(lua, "ipairsForArray");
                lua_setfield(lua, -2, "__ipairs");
                setFunction<+[](lua_State* state) -> int {
                    luaL_checkudata(state, 1, typeid(View).name());
                    lua_pushvalue(state, 1);
                    lua_pushinteger(state, 0);
                    pushFunction<+[](lua_State* thread) -> int {
                        const auto& value
                            = static_cast<const View*>(lua_touserdata(thread, lua_upvalueindex(1)))->mStore;
                        const auto index = static_cast<std::size_t>(lua_tonumber(thread, lua_upvalueindex(2)));
                        if (index >= value.getSize())
                        {
                            lua_pushnil(thread);
                            lua_pushnil(thread);
                        }
                        else
                        {
                            lua_pushnumber(thread, static_cast<lua_Number>(index + 1));
                            lua_replace(thread, lua_upvalueindex(2));
                            const auto* record = value.at(index);
                            LuaUtil::pushRefId(thread, record->mId);
                            pushVariant(thread, record);
                        }
                        return 2;
                    }>(state, 2);
                    return 1;
                }>(lua, "__pairs");
            }
            lua_pop(lua, 1);
            pushUserdata(lua, type, View{ store });
        }

        void initGameSettingBindings(lua_State* lua, MWWorld::Store<ESM::GameSetting>& store)
        {
            lua_newtable(lua);
            pushVariantStore(lua, store);
            lua_setfield(lua, -2, "records");
            LuaUtil::Binding::pushFunction<+[](lua_State* state) -> int {
                lua_newtable(state);
                for (const auto& [key, value] : Fallback::Map::getIntFallbackMap())
                {
                    lua_pushinteger(state, value);
                    lua_setfield(state, -2, key.c_str());
                }
                for (const auto& [key, value] : Fallback::Map::getFloatFallbackMap())
                {
                    lua_pushnumber(state, value);
                    lua_setfield(state, -2, key.c_str());
                }
                for (const auto& [key, value] : Fallback::Map::getNonNumericFallbackMap())
                {
                    LuaUtil::Binding::pushString(state, value);
                    lua_setfield(state, -2, key.c_str());
                }
                return 1;
            }>(lua);
            lua_setfield(lua, -2, "getFallbacks");
            LuaUtil::wrapReadOnly(lua);
        }

        void initGlobalVariableBindings(lua_State* lua, MWWorld::Store<ESM::Global>& store)
        {
            lua_newtable(lua);
            pushVariantStore(lua, store);
            lua_setfield(lua, -2, "records");
            LuaUtil::wrapReadOnly(lua);
        }

        template <auto Parse, class StoreT>
        void addContentRecords(lua_State* lua, StoreT& store)
        {
            using namespace LuaUtil::Binding;
            using T = std::remove_cv_t<std::remove_pointer_t<decltype(store.at(0))>>;
            using View = MutableStore<T>;
            const char* type = typeid(View).name();
            if (luaL_newmetatable(lua, type))
            {
                setFunction<+[](lua_State* state) -> int {
                    const auto& view = *static_cast<const View*>(luaL_checkudata(state, 1, typeid(View).name()));
                    lua_pushnumber(state, static_cast<lua_Number>(view.mStore.getSize()));
                    return 1;
                }>(lua, "__len");
                setFunction<+[](lua_State* state) -> int {
                    const auto& view = *static_cast<const View*>(luaL_checkudata(state, 1, typeid(View).name()));
                    if (const auto* record = findRecord(state, 2, view.mStore))
                        pushMutableRecord(state, MutableRecord<T>{ view.mStore, record->mId });
                    else
                        lua_pushnil(state);
                    return 1;
                }>(lua, "__index");
                setFunction<+[](lua_State* state) -> int {
                    const auto& view = *static_cast<const View*>(luaL_checkudata(state, 1, typeid(View).name()));
                    const auto id = validateId(checkString(state, 2));
                    if (lua_isnil(state, 3))
                        view.mStore.eraseStatic(id);
                    else
                    {
                        T record;
                        if (lua_istable(state, 3))
                            record = view.mParse(state, 3);
                        else if (const auto* other = readMutableRecord<T>(state, 3))
                            record = other->find();
                        else
                            throw std::runtime_error("Expected a record or table");
                        record.mId = id;
                        view.mStore.insertStatic(record);
                    }
                    return 0;
                }>(lua, "__newindex");
                setArrayIteration(lua);
            }
            lua_pop(lua, 1);
            pushUserdata(lua, type, View{ store, Parse });
            lua_setfield(lua, -2, "records");
        }

        void initActivatorBindings(lua_State* lua, MWWorld::Store<ESM::Activator>& store)
        {
            addMutableActivatorType(lua);
            lua_newtable(lua);
            addContentRecords<&MWLua::tableToActivator>(lua, store);
            LuaUtil::wrapReadOnly(lua);
        }

        void initApparatusBindings(lua_State* lua, MWWorld::Store<ESM::Apparatus>& store)
        {
            addMutableApparatusType(lua);
            lua_newtable(lua);
            addContentRecords<&MWLua::tableToApparatus>(lua, store);
            addApparatusTypeConstants(lua);
            LuaUtil::wrapReadOnly(lua);
        }

        void initAttributeBindings(lua_State* lua, MWWorld::Store<ESM::Attribute>& store)
        {
            addMutableAttributeType(lua);
            lua_newtable(lua);
            addContentRecords<&MWLua::tableToAttribute>(lua, store);
            LuaUtil::wrapReadOnly(lua);
        }

        void initBookBindings(lua_State* lua, MWWorld::Store<ESM::Book>& store)
        {
            addMutableBookType(lua);
            lua_newtable(lua);
            addContentRecords<&MWLua::tableToBook>(lua, store);
            LuaUtil::wrapReadOnly(lua);
        }

        void initClassBindings(lua_State* lua, MWWorld::Store<ESM::Class>& store)
        {
            addMutableClassType(lua);
            lua_newtable(lua);
            addContentRecords<&MWLua::tableToClass>(lua, store);
            LuaUtil::wrapReadOnly(lua);
        }

        void initDoorBindings(lua_State* lua, MWWorld::Store<ESM::Door>& store)
        {
            addMutableDoorType(lua);
            lua_newtable(lua);
            addContentRecords<&MWLua::tableToDoor>(lua, store);
            LuaUtil::wrapReadOnly(lua);
        }

        void initEnchantmentBindings(lua_State* lua, MWWorld::Store<ESM::Enchantment>& store)
        {
            addMutableEnchantmentType(lua);
            lua_newtable(lua);
            addContentRecords<&MWLua::tableToEnchantment>(lua, store);
            Native::constants<ESM::Enchantment::Type>(lua, "TYPE",
                {
                    { "CastOnce", ESM::Enchantment::Type::CastOnce },
                    { "CastOnStrike", ESM::Enchantment::Type::WhenStrikes },
                    { "CastOnUse", ESM::Enchantment::Type::WhenUsed },
                    { "ConstantEffect", ESM::Enchantment::Type::ConstantEffect },
                });
            LuaUtil::wrapReadOnly(lua);
        }

        void initFactionBindings(lua_State* lua, MWWorld::Store<ESM::Faction>& store)
        {
            addMutableFactionType(lua);
            lua_newtable(lua);
            addContentRecords<&MWLua::tableToFaction>(lua, store);
            LuaUtil::wrapReadOnly(lua);
        }

        void initIngredientBindings(lua_State* lua, MWWorld::Store<ESM::Ingredient>& store)
        {
            addMutableIngredientType(lua);
            lua_newtable(lua);
            addContentRecords<&MWLua::tableToIngredient>(lua, store);
            LuaUtil::wrapReadOnly(lua);
        }

        void initLevCreatureBindings(lua_State* lua, MWWorld::Store<ESM::CreatureLevList>& store)
        {
            addMutableCreatureLevListType(lua);
            lua_newtable(lua);
            addContentRecords<&MWLua::tableToCreatureLevList>(lua, store);
            LuaUtil::wrapReadOnly(lua);
        }

        void initLevItemBindings(lua_State* lua, MWWorld::Store<ESM::ItemLevList>& store)
        {
            addMutableItemLevListType(lua);
            lua_newtable(lua);
            addContentRecords<&MWLua::tableToItemLevList>(lua, store);
            LuaUtil::wrapReadOnly(lua);
        }

        void initLightBindings(lua_State* lua, MWWorld::Store<ESM::Light>& store)
        {
            addMutableLightType(lua);
            lua_newtable(lua);
            addContentRecords<&MWLua::tableToLight>(lua, store);
            LuaUtil::wrapReadOnly(lua);
        }

        void initLockpickBindings(lua_State* lua, MWWorld::Store<ESM::Lockpick>& store)
        {
            addMutableLockpickType(lua);
            lua_newtable(lua);
            addContentRecords<&MWLua::tableToLockpick>(lua, store);
            LuaUtil::wrapReadOnly(lua);
        }

        void initMagicEffectBindings(lua_State* lua, MWWorld::Store<ESM::MagicEffect>& store)
        {
            addMutableMagicEffectType(lua);
            lua_newtable(lua);
            addContentRecords<&MWLua::tableToMagicEffect>(lua, store);
            // We can't get rid of the GMST table engine side because mwscript needs it, so intead of copying it into a
            // Lua file we've got this hidden function to generate it
            LuaUtil::Binding::setFunction<+[](lua_State* state) -> int {
                lua_newtable(state);
                for (int i = 0; i < ESM::MagicEffect::Length; ++i)
                {
                    const ESM::RefId effect = ESM::MagicEffect::indexToRefId(i);
                    const std::string_view gmst = ESM::MagicEffect::refIdToGmstString(effect);
                    Native::push(state, effect);
                    Native::push(state, gmst);
                    lua_rawset(state, -3);
                }
                return 1;
            }>(lua, "_getGMSTs");
            LuaUtil::wrapReadOnly(lua);
        }

        void initMiscBindings(lua_State* lua, MWWorld::Store<ESM::Miscellaneous>& store)
        {
            addMutableMiscType(lua);
            lua_newtable(lua);
            addContentRecords<&MWLua::tableToMisc>(lua, store);
            LuaUtil::wrapReadOnly(lua);
        }

        void initPotionBindings(lua_State* lua, MWWorld::Store<ESM::Potion>& store)
        {
            addMutablePotionType(lua);
            lua_newtable(lua);
            addContentRecords<&MWLua::tableToPotion>(lua, store);
            LuaUtil::wrapReadOnly(lua);
        }

        void initProbeBindings(lua_State* lua, MWWorld::Store<ESM::Probe>& store)
        {
            addMutableProbeType(lua);
            lua_newtable(lua);
            addContentRecords<&MWLua::tableToProbe>(lua, store);
            LuaUtil::wrapReadOnly(lua);
        }

        void initRaceBindings(lua_State* lua, MWWorld::Store<ESM::Race>& store)
        {
            addMutableRaceType(lua);
            lua_newtable(lua);
            addContentRecords<&MWLua::tableToRace>(lua, store);
            LuaUtil::wrapReadOnly(lua);
        }

        void initRepairBindings(lua_State* lua, MWWorld::Store<ESM::Repair>& store)
        {
            addMutableRepairType(lua);
            lua_newtable(lua);
            addContentRecords<&MWLua::tableToRepair>(lua, store);
            LuaUtil::wrapReadOnly(lua);
        }

        void initSkillBindings(lua_State* lua, MWWorld::Store<ESM::Skill>& store)
        {
            addMutableSkillType(lua);
            lua_newtable(lua);
            addContentRecords<&MWLua::tableToSkill>(lua, store);
            LuaUtil::wrapReadOnly(lua);
        }

        void initSpellBindings(lua_State* lua, MWWorld::Store<ESM::Spell>& store)
        {
            addMutableSpellType(lua);
            lua_newtable(lua);
            addContentRecords<&MWLua::tableToSpell>(lua, store);
            Native::constants<ESM::Spell::SpellType>(lua, "TYPE",
                {
                    { "Spell", ESM::Spell::ST_Spell },
                    { "Ability", ESM::Spell::ST_Ability },
                    { "Blight", ESM::Spell::ST_Blight },
                    { "Disease", ESM::Spell::ST_Disease },
                    { "Curse", ESM::Spell::ST_Curse },
                    { "Power", ESM::Spell::ST_Power },
                });
            LuaUtil::wrapReadOnly(lua);
        }

        void initStaticBindings(lua_State* lua, MWWorld::Store<ESM::Static>& store)
        {
            addMutableStaticType(lua);
            lua_newtable(lua);
            addContentRecords<&MWLua::tableToStatic>(lua, store);
            LuaUtil::wrapReadOnly(lua);
        }

        void initSoundBindings(lua_State* lua, MWWorld::Store<ESM::Sound>& store)
        {
            addMutableSoundType(lua);
            lua_newtable(lua);
            addContentRecords<&MWLua::tableToSound>(lua, store);
            LuaUtil::wrapReadOnly(lua);
        }

        void initWeatherBindings(lua_State* lua, MWWorld::WeatherStore& store)
        {
            addMutableWeatherType(lua);
            lua_newtable(lua);
            addContentRecords<&MWLua::tableToWeather>(lua, store);
            LuaUtil::wrapReadOnly(lua);
        }
    }

    void pushContentPackage(const Context& context)
    {
        auto* lua = context.mLua->unsafeState();
        lua_newtable(lua);
        MWWorld::ESMStore& esmStore = *MWBase::Environment::get().getESMStore();
        initActivatorBindings(lua, esmStore.getWritable<ESM::Activator>());
        lua_setfield(lua, -2, "activators");
        initApparatusBindings(lua, esmStore.getWritable<ESM::Apparatus>());
        lua_setfield(lua, -2, "apparatuses");
        initAttributeBindings(lua, esmStore.getWritable<ESM::Attribute>());
        lua_setfield(lua, -2, "attributes");
        initBookBindings(lua, esmStore.getWritable<ESM::Book>());
        lua_setfield(lua, -2, "books");
        initClassBindings(lua, esmStore.getWritable<ESM::Class>());
        lua_setfield(lua, -2, "classes");
        initDoorBindings(lua, esmStore.getWritable<ESM::Door>());
        lua_setfield(lua, -2, "doors");
        initEnchantmentBindings(lua, esmStore.getWritable<ESM::Enchantment>());
        lua_setfield(lua, -2, "enchantments");
        initFactionBindings(lua, esmStore.getWritable<ESM::Faction>());
        lua_setfield(lua, -2, "factions");
        initGameSettingBindings(lua, esmStore.getWritable<ESM::GameSetting>());
        lua_setfield(lua, -2, "gameSettings");
        initGlobalVariableBindings(lua, esmStore.getWritable<ESM::Global>());
        lua_setfield(lua, -2, "globals");
        initIngredientBindings(lua, esmStore.getWritable<ESM::Ingredient>());
        lua_setfield(lua, -2, "ingredients");
        initLevCreatureBindings(lua, esmStore.getWritable<ESM::CreatureLevList>());
        lua_setfield(lua, -2, "levelledCreatures");
        initLevItemBindings(lua, esmStore.getWritable<ESM::ItemLevList>());
        lua_setfield(lua, -2, "levelledItems");
        initLightBindings(lua, esmStore.getWritable<ESM::Light>());
        lua_setfield(lua, -2, "lights");
        initLockpickBindings(lua, esmStore.getWritable<ESM::Lockpick>());
        lua_setfield(lua, -2, "lockpicks");
        initMagicEffectBindings(lua, esmStore.getWritable<ESM::MagicEffect>());
        lua_setfield(lua, -2, "magicEffects");
        initMiscBindings(lua, esmStore.getWritable<ESM::Miscellaneous>());
        lua_setfield(lua, -2, "miscs");
        initPotionBindings(lua, esmStore.getWritable<ESM::Potion>());
        lua_setfield(lua, -2, "potions");
        initProbeBindings(lua, esmStore.getWritable<ESM::Probe>());
        lua_setfield(lua, -2, "probes");
        initRaceBindings(lua, esmStore.getWritable<ESM::Race>());
        lua_setfield(lua, -2, "races");
        initRepairBindings(lua, esmStore.getWritable<ESM::Repair>());
        lua_setfield(lua, -2, "repairs");
        initSkillBindings(lua, esmStore.getWritable<ESM::Skill>());
        lua_setfield(lua, -2, "skills");
        initSpellBindings(lua, esmStore.getWritable<ESM::Spell>());
        lua_setfield(lua, -2, "spells");
        initStaticBindings(lua, esmStore.getWritable<ESM::Static>());
        lua_setfield(lua, -2, "statics");
        initSoundBindings(lua, esmStore.getWritable<ESM::Sound>());
        lua_setfield(lua, -2, "sounds");
        initWeatherBindings(lua, MWBase::Environment::get().getWorld()->getAllWeather());
        lua_setfield(lua, -2, "weathers");
        Native::constants<ESM::RangeType>(lua, "RANGE",
            {
                { "Self", ESM::RT_Self },
                { "Touch", ESM::RT_Touch },
                { "Target", ESM::RT_Target },
            });
        LuaUtil::wrapReadOnly(lua);
    }
}
