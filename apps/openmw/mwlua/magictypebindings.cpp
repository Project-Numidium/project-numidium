#include "magictypebindings.hpp"

#include <components/esm3/loadalch.hpp>
#include <components/esm3/loadench.hpp>
#include <components/esm3/loadmgef.hpp>
#include <components/esm3/loadspel.hpp>
#include <components/lua/util.hpp>
#include <components/misc/color.hpp>

#include "../mwbase/environment.hpp"
#include "../mwworld/esmstore.hpp"

#include "recordstore.hpp"
#include "types/nativerecord.hpp"

#include <format>
#include <variant>

namespace
{
    struct MutableEffectsList
    {
        std::variant<MWLua::MutableRecord<ESM::Enchantment>, MWLua::MutableRecord<ESM::Potion>,
            MWLua::MutableRecord<ESM::Spell>>
            mRecord;

        ESM::EffectList& find()
        {
            return std::visit([](auto& rec) -> ESM::EffectList& { return rec.find().mEffects; }, mRecord);
        }

        const ESM::EffectList& find() const
        {
            return std::visit([](const auto& rec) -> const ESM::EffectList& { return rec.find().mEffects; }, mRecord);
        }
    };

    struct MutableENAMstruct
    {
        MutableEffectsList mList;
        uint32_t mIndex;

        ESM::IndexedENAMstruct& find() { return mList.find().mList.at(mIndex); }

        const ESM::IndexedENAMstruct& find() const { return mList.find().mList.at(mIndex); }
    };
}

namespace MWLua
{
    namespace
    {
        constexpr char effectParamsType[] = "ESM3_EffectParams";
        constexpr char mutableEffectParamsType[] = "ESM3_MutableEffectParams";
        constexpr char effectListType[] = "ESM3_MutableEffectsList";

        template <class T, bool Writable>
        void addEffectsProperty(Types::RecordFields<T, Writable>& type)
        {
            if constexpr (Writable)
                type.template stackProperty<[](lua_State* lua, const MutableRecord<T>& record) {
                    LuaUtil::Binding::pushUserdata(lua, effectListType, MutableEffectsList{ record });
                },
                    [](lua_State* lua, MutableRecord<T>& record, int index) {
                        auto& effects = record.find().mEffects;
                        if (lua_isnil(lua, index))
                            effects.mList.clear();
                        else
                            effects = tableToEffectList(lua, index);
                    }>("effects");
            else
                type.template stackProperty<[](lua_State* lua, const RecordValue<T>& record) {
                    const auto& effects = record.mRecord->mEffects.mList;
                    lua_createtable(lua, static_cast<int>(effects.size()), 0);
                    for (std::size_t i = 0; i < effects.size(); ++i)
                    {
                        LuaUtil::Binding::pushUserdata(lua, effectParamsType, effects[i]);
                        lua_rawseti(lua, -2, static_cast<int>(i + 1));
                    }
                }>("effects");
        }

        template <bool Writable>
        void addPotionType(lua_State* lua)
        {
            Types::RecordFields<ESM::Potion, Writable> record(lua, "ESM3_Potion");
            record.idProperty(false);

            record.template field<&ESM::Potion::mName>("name");
            record.model();
            record.icon();
            record.template field<&ESM::Potion::mScript>("mwscript");
            record.template field<&ESM::Potion::mData, &ESM::Potion::ALDTstruct::mWeight>("weight");
            record.template field<&ESM::Potion::mData, &ESM::Potion::ALDTstruct::mValue>("value");
            record.template flag<ESM::Potion::Autocalc, &ESM::Potion::mData, &ESM::Potion::ALDTstruct::mFlags>(
                "isAutocalc");
            addEffectsProperty(record);
            record.finish();
        }

        using namespace LuaUtil::Binding;
        constexpr std::pair<std::string_view, ESM::RefId ESM::ENAMstruct::*> effectIds[]
            = { { "id", &ESM::ENAMstruct::mEffectID }, { "affectedSkill", &ESM::ENAMstruct::mSkill },
                  { "affectedAttribute", &ESM::ENAMstruct::mAttribute } };
        constexpr std::pair<std::string_view, int32_t ESM::ENAMstruct::*> effectNumbers[]
            = { { "range", &ESM::ENAMstruct::mRange }, { "area", &ESM::ENAMstruct::mArea },
                  { "magnitudeMin", &ESM::ENAMstruct::mMagnMin }, { "magnitudeMax", &ESM::ENAMstruct::mMagnMax },
                  { "duration", &ESM::ENAMstruct::mDuration } };

        ESM::IndexedENAMstruct readEffectParams(lua_State* lua, int index)
        {
            if (const auto* effect
                = static_cast<const MutableENAMstruct*>(testUserdata(lua, index, mutableEffectParamsType)))
                return effect->find();
            if (const auto* effect
                = static_cast<const ESM::IndexedENAMstruct*>(testUserdata(lua, index, effectParamsType)))
                return *effect;
            const Types::DraftTable draft(lua, index);
            ESM::IndexedENAMstruct result{};
            auto& data = result.mData;
            draft.assign("id", data.mEffectID);
            const auto& store = MWBase::Environment::get().getESMStore()->get<ESM::MagicEffect>();
            if (!store.search(data.mEffectID))
                throw std::runtime_error("EffectParams require a valid magic effect id");
            draft.assign("affectedSkill", data.mSkill);
            draft.assign("affectedAttribute", data.mAttribute);
            data.mRange = draft.get<int>("range").value_or(0);
            if (data.mRange != ESM::RT_Self && data.mRange != ESM::RT_Touch && data.mRange != ESM::RT_Target)
                throw std::runtime_error("invalid range type");
            data.mArea = std::max(draft.get<int>("area").value_or(0), 0);
            data.mMagnMin = draft.get<int>("magnitudeMin").value_or(0);
            data.mMagnMax = std::max(draft.get<int>("magnitudeMax").value_or(0), data.mMagnMin);
            data.mDuration = std::max(draft.get<int>("duration").value_or(0), 0);
            return result;
        }

        void pushEffectField(lua_State* lua, const ESM::IndexedENAMstruct& effect, std::string_view key)
        {
            for (const auto& [name, member] : effectIds)
            {
                if (key == name)
                {
                    LuaUtil::pushRefId(lua, effect.mData.*member);
                    return;
                }
            }
            for (const auto& [name, member] : effectNumbers)
            {
                if (key == name)
                {
                    lua_pushinteger(lua, effect.mData.*member);
                    return;
                }
            }
            lua_pushnil(lua);
        }

        void registerEffectParams(lua_State* lua)
        {
            if (luaL_newmetatable(lua, effectParamsType))
            {
                setFunction<+[](lua_State* state) -> int {
                    const auto& value
                        = *static_cast<const ESM::IndexedENAMstruct*>(luaL_checkudata(state, 1, effectParamsType));
                    pushString(state, std::format("ESM3_EffectParams[{}]", value.mData.mEffectID.toDebugString()));
                    return 1;
                }>(lua, "__tostring");
                setFunction<+[](lua_State* state) -> int {
                    const auto& value
                        = *static_cast<const ESM::IndexedENAMstruct*>(luaL_checkudata(state, 1, effectParamsType));
                    const auto key = checkString(state, 2);
                    if (key == "index")
                        lua_pushnumber(state, value.mIndex);
                    else if (key == "effect")
                        pushRecord(state,
                            MWBase::Environment::get().getESMStore()->get<ESM::MagicEffect>().find(
                                value.mData.mEffectID));
                    else
                        pushEffectField(state, value, key);
                    return 1;
                }>(lua, "__index");
            }
            lua_pop(lua, 1);
        }

        void registerEffectsList(lua_State* lua)
        {
            if (luaL_newmetatable(lua, mutableEffectParamsType))
            {
                setFunction<+[](lua_State* state) -> int {
                    const auto& view
                        = *static_cast<const MutableENAMstruct*>(luaL_checkudata(state, 1, mutableEffectParamsType));
                    const auto key = checkString(state, 2);
                    if (key == "index")
                        lua_pushnumber(state, view.mIndex);
                    else
                        pushEffectField(state, view.find(), key);
                    return 1;
                }>(lua, "__index");
                setFunction<+[](lua_State* state) -> int {
                    auto& data = static_cast<MutableENAMstruct*>(luaL_checkudata(state, 1, mutableEffectParamsType))
                                     ->find()
                                     .mData;
                    const auto key = checkString(state, 2);
                    for (const auto& [name, member] : effectIds)
                    {
                        if (key == name)
                        {
                            data.*member = Types::readField<ESM::RefId>(state, 3);
                            return 0;
                        }
                    }
                    for (const auto& [name, member] : effectNumbers)
                    {
                        if (key == name)
                        {
                            data.*member = checkInteger<int32_t>(state, 3);
                            return 0;
                        }
                    }
                    throw std::runtime_error("Effect parameter is read-only");
                }>(lua, "__newindex");
            }
            lua_pop(lua, 1);

            if (luaL_newmetatable(lua, effectListType))
            {
                setFunction<+[](lua_State* state) -> int {
                    const auto& view
                        = *static_cast<const MutableEffectsList*>(luaL_checkudata(state, 1, effectListType));
                    lua_pushnumber(state, static_cast<lua_Number>(view.find().mList.size()));
                    return 1;
                }>(lua, "__len");
                setFunction<+[](lua_State* state) -> int {
                    const auto& view
                        = *static_cast<const MutableEffectsList*>(luaL_checkudata(state, 1, effectListType));
                    if (const auto index = collectionIndex(state, 2, view.find().mList.size()))
                        pushUserdata(
                            state, mutableEffectParamsType, MutableENAMstruct{ view, static_cast<uint32_t>(*index) });
                    else
                        lua_pushnil(state);
                    return 1;
                }>(lua, "__index");
                setFunction<+[](lua_State* state) -> int {
                    auto& effects = static_cast<MutableEffectsList*>(luaL_checkudata(state, 1, effectListType))->find();
                    const auto index = collectionIndex(state, 2, effects.mList.size() + 1);
                    if (!index)
                        throw std::runtime_error("index out of range");
                    if (lua_isnil(state, 3))
                    {
                        if (*index < effects.mList.size())
                            effects.mList.erase(effects.mList.begin() + *index);
                    }
                    else
                    {
                        auto value = readEffectParams(state, 3);
                        if (*index == effects.mList.size())
                            effects.mList.emplace_back(std::move(value));
                        else
                            effects.mList[*index] = std::move(value);
                    }
                    effects.updateIndexes();
                    return 0;
                }>(lua, "__newindex");
                setArrayIteration(lua);
            }
            lua_pop(lua, 1);
        }

        template <bool Writable>
        void addSpellType(lua_State* lua)
        {
            Types::RecordFields<ESM::Spell, Writable> record(lua, "ESM3_Spell");
            record.idProperty(false);

            record.template field<&ESM::Spell::mName>("name");
            record.template field<&ESM::Spell::mData, &ESM::Spell::SPDTstruct::mType>("type");
            record.template field<&ESM::Spell::mData, &ESM::Spell::SPDTstruct::mCost>("cost");
            record.template flag<ESM::Spell::F_Always, &ESM::Spell::mData, &ESM::Spell::SPDTstruct::mFlags>(
                "alwaysSucceedFlag");
            record.template flag<ESM::Spell::F_PCStart, &ESM::Spell::mData, &ESM::Spell::SPDTstruct::mFlags>(
                "starterSpellFlag");
            if constexpr (!Writable)
            {
                // Deprecated for consistency with other record types
                record.template flag<ESM::Spell::F_Autocalc, &ESM::Spell::mData, &ESM::Spell::SPDTstruct::mFlags>(
                    "autocalcFlag");
            }
            record.template flag<ESM::Spell::F_Autocalc, &ESM::Spell::mData, &ESM::Spell::SPDTstruct::mFlags>(
                "isAutocalc");
            addEffectsProperty(record);
            record.finish();
        }

        template <bool Writable>
        void addEnchantmentType(lua_State* lua)
        {
            Types::RecordFields<ESM::Enchantment, Writable> record(lua, "ESM3_Enchantment");
            record.idProperty(false);

            record.template field<&ESM::Enchantment::mData, &ESM::Enchantment::ENDTstruct::mType>("type");
            record.template field<&ESM::Enchantment::mData, &ESM::Enchantment::ENDTstruct::mCost>("cost");
            record.template field<&ESM::Enchantment::mData, &ESM::Enchantment::ENDTstruct::mCharge>("charge");
            if constexpr (!Writable)
            {
                // Deprecated for consistency with other record types
                record.template flag<ESM::Enchantment::Autocalc, &ESM::Enchantment::mData,
                    &ESM::Enchantment::ENDTstruct::mFlags>("autocalcFlag");
            }
            record.template flag<ESM::Enchantment::Autocalc, &ESM::Enchantment::mData,
                &ESM::Enchantment::ENDTstruct::mFlags>("isAutocalc");
            addEffectsProperty(record);
            record.finish();
        }

        void assignColor(ESM::MagicEffect& effect, const Misc::Color& color)
        {
            effect.mData.mRed = std::clamp(static_cast<int32_t>(color.r() * 255), 0, 255);
            effect.mData.mGreen = std::clamp(static_cast<int32_t>(color.g() * 255), 0, 255);
            effect.mData.mBlue = std::clamp(static_cast<int32_t>(color.b() * 255), 0, 255);
        }

        template <bool Writable>
        void addMagicEffectType(lua_State* lua)
        {
            Types::RecordFields<ESM::MagicEffect, Writable> record(lua, "ESM3_MagicEffect");
            record.idProperty(false);

            record.icon();
            record.template field<&ESM::MagicEffect::mParticle>("particle");
            record.template flag<ESM::MagicEffect::ContinuousVfx, &ESM::MagicEffect::mData,
                &ESM::MagicEffect::MEDTstruct::mFlags>("continuousVfx");
            record.template field<&ESM::MagicEffect::mAreaSound>("areaSound");
            record.template field<&ESM::MagicEffect::mBoltSound>("boltSound");
            record.template field<&ESM::MagicEffect::mCastSound>("castSound");
            record.template field<&ESM::MagicEffect::mHitSound>("hitSound");
            record.template field<&ESM::MagicEffect::mArea>("areaStatic");
            record.template field<&ESM::MagicEffect::mBolt>("bolt");
            record.template field<&ESM::MagicEffect::mCasting>("castStatic");
            record.template field<&ESM::MagicEffect::mHit>("hitStatic");
            record.template field<&ESM::MagicEffect::mName>("name");
            record.template field<&ESM::MagicEffect::mData, &ESM::MagicEffect::MEDTstruct::mSchool>("school");
            record.template field<&ESM::MagicEffect::mData, &ESM::MagicEffect::MEDTstruct::mBaseCost>("baseCost");
            record.template property<[](const ESM::MagicEffect& value) {
                return Misc::Color(
                    value.mData.mRed / 255.f, value.mData.mGreen / 255.f, value.mData.mBlue / 255.f, 1.f);
            },
                [](ESM::MagicEffect& value, lua_State* state, int index) {
                    assignColor(value, Types::readField<Misc::Color>(state, index));
                }>("color");
            record.template reverseFlag<ESM::MagicEffect::NoDuration, &ESM::MagicEffect::mData,
                &ESM::MagicEffect::MEDTstruct::mFlags>("hasDuration");
            record.template reverseFlag<ESM::MagicEffect::NoMagnitude, &ESM::MagicEffect::mData,
                &ESM::MagicEffect::MEDTstruct::mFlags>("hasMagnitude");
            // TODO: Not self-explanatory. Needs either a better name or documentation. The description in
            // loadmgef.hpp is uninformative.
            record.template flag<ESM::MagicEffect::AppliedOnce, &ESM::MagicEffect::mData,
                &ESM::MagicEffect::MEDTstruct::mFlags>("isAppliedOnce");
            record.template flag<ESM::MagicEffect::Harmful, &ESM::MagicEffect::mData,
                &ESM::MagicEffect::MEDTstruct::mFlags>("harmful");
            record.template flag<ESM::MagicEffect::CasterLinked, &ESM::MagicEffect::mData,
                &ESM::MagicEffect::MEDTstruct::mFlags>("casterLinked");
            record.template flag<ESM::MagicEffect::NonRecastable, &ESM::MagicEffect::mData,
                &ESM::MagicEffect::MEDTstruct::mFlags>("nonRecastable");

            record.template flag<ESM::MagicEffect::TargetAttribute, &ESM::MagicEffect::mData,
                &ESM::MagicEffect::MEDTstruct::mFlags>("hasAttribute");
            record.template flag<ESM::MagicEffect::TargetSkill, &ESM::MagicEffect::mData,
                &ESM::MagicEffect::MEDTstruct::mFlags>("hasSkill");
            record.template flag<ESM::MagicEffect::CastSelf, &ESM::MagicEffect::mData,
                &ESM::MagicEffect::MEDTstruct::mFlags>("onSelf");
            record.template flag<ESM::MagicEffect::CastTouch, &ESM::MagicEffect::mData,
                &ESM::MagicEffect::MEDTstruct::mFlags>("onTouch");
            record.template flag<ESM::MagicEffect::CastTarget, &ESM::MagicEffect::mData,
                &ESM::MagicEffect::MEDTstruct::mFlags>("onTarget");
            record.template flag<ESM::MagicEffect::Unreflectable, &ESM::MagicEffect::mData,
                &ESM::MagicEffect::MEDTstruct::mFlags>("unreflectable");
            record.template flag<ESM::MagicEffect::AllowSpellmaking, &ESM::MagicEffect::mData,
                &ESM::MagicEffect::MEDTstruct::mFlags>("allowsSpellmaking");
            record.template flag<ESM::MagicEffect::AllowEnchanting, &ESM::MagicEffect::mData,
                &ESM::MagicEffect::MEDTstruct::mFlags>("allowsEnchanting");
            record.template flag<ESM::MagicEffect::NegativeLight, &ESM::MagicEffect::mData,
                &ESM::MagicEffect::MEDTstruct::mFlags>("negativeLight");
            record.template field<&ESM::MagicEffect::mData, &ESM::MagicEffect::MEDTstruct::mSpeed>("speed");
            record.template field<&ESM::MagicEffect::mDescription>("description");
            record.finish();
        }
    }

    void addSpellBindings(lua_State* state)
    {
        addSpellType<false>(state);
    }

    void addMutableSpellType(lua_State* lua)
    {
        addSpellType<true>(lua);
    }

    ESM::Spell tableToSpell(lua_State* lua, int index)
    {
        const Types::DraftTable rec(lua, index);
        auto spell = rec.fromTemplate<ESM::Spell>();
        rec.assign("name", spell.mName);
        rec.assign("type", spell.mData.mType);
        if (spell.mData.mType < ESM::Spell::ST_Spell || spell.mData.mType > ESM::Spell::ST_Power)
            throw std::runtime_error("Invalid spell type");
        rec.assign("cost", spell.mData.mCost);
        rec.flag("alwaysSucceedFlag", spell.mData.mFlags, ESM::Spell::F_Always);
        rec.flag("starterSpellFlag", spell.mData.mFlags, ESM::Spell::F_PCStart);
        rec.flag("isAutocalc", spell.mData.mFlags, ESM::Spell::F_Autocalc);
        rec.withField(
            "effects", [&](lua_State* state, int field) { spell.mEffects = tableToEffectList(state, field); });

        return spell;
    }

    void addEnchantmentBindings(lua_State* state)
    {
        addEnchantmentType<false>(state);
    }

    void addMutableEnchantmentType(lua_State* lua)
    {
        addEnchantmentType<true>(lua);
    }

    ESM::Enchantment tableToEnchantment(lua_State* lua, int index)
    {
        const Types::DraftTable rec(lua, index);
        auto enchantment = rec.fromTemplate<ESM::Enchantment>();
        rec.assign("type", enchantment.mData.mType);
        if (enchantment.mData.mType < ESM::Enchantment::CastOnce
            || enchantment.mData.mType > ESM::Enchantment::ConstantEffect)
            throw std::runtime_error("Invalid enchantment type");
        rec.assign("cost", enchantment.mData.mCost);
        rec.assign("charge", enchantment.mData.mCharge);
        rec.flag("isAutocalc", enchantment.mData.mFlags, ESM::Enchantment::Autocalc);
        rec.withField(
            "effects", [&](lua_State* state, int field) { enchantment.mEffects = tableToEffectList(state, field); });

        return enchantment;
    }

    void addEffectParamsBindings(lua_State* state)
    {
        registerEffectParams(state);
    }

    void pushEffectParams(lua_State* lua, const ESM::IndexedENAMstruct& effect)
    {
        registerEffectParams(lua);
        LuaUtil::Binding::pushUserdata(lua, effectParamsType, effect);
    }
    void addPotionType(lua_State* lua)
    {
        addPotionType<false>(lua);
    }

    void addMutablePotionType(lua_State* lua)
    {
        addPotionType<true>(lua);
        registerEffectsList(lua);
    }

    ESM::EffectList tableToEffectList(lua_State* lua, int index)
    {
        index = LuaUtil::Binding::absoluteIndex(lua, index);
        if (const auto* source = static_cast<const MutableEffectsList*>(testUserdata(lua, index, effectListType)))
            return source->find();
        if (!lua_istable(lua, index))
            throw std::runtime_error("Expected a table of effects");
        const int count = static_cast<int>(lua_objlen(lua, index));
        ESM::EffectList result;
        result.mList.reserve(count);
        for (int i = 1; i <= count; ++i)
        {
            lua_pushinteger(lua, i);
            lua_gettable(lua, index);
            result.mList.push_back(readEffectParams(lua, -1));
            lua_pop(lua, 1);
        }
        result.updateIndexes();
        return result;
    }

    void addMagicEffectType(lua_State* lua)
    {
        addMagicEffectType<false>(lua);
    }

    void addMutableMagicEffectType(lua_State* lua)
    {
        addMagicEffectType<true>(lua);
    }

    ESM::MagicEffect tableToMagicEffect(lua_State* lua, int index)
    {
        const Types::DraftTable rec(lua, index);
        auto effect = rec.fromTemplate<ESM::MagicEffect>();
        rec.assign("icon", effect.mIcon);
        rec.assign("particle", effect.mParticle);
        rec.flag("continuousVfx", effect.mData.mFlags, ESM::MagicEffect::ContinuousVfx);
        rec.assign("areaSound", effect.mAreaSound);
        rec.assign("boltSound", effect.mBoltSound);
        rec.assign("castSound", effect.mCastSound);
        rec.assign("hitSound", effect.mHitSound);
        rec.assign("areaStatic", effect.mArea);
        rec.assign("bolt", effect.mBolt);
        rec.assign("castStatic", effect.mCasting);
        rec.assign("hitStatic", effect.mHit);
        rec.assign("name", effect.mName);
        rec.assign("school", effect.mData.mSchool);
        rec.assign("baseCost", effect.mData.mBaseCost);
        if (const auto color = rec.get<Misc::Color>("color"))
            assignColor(effect, *color);
        rec.reverseFlag("hasDuration", effect.mData.mFlags, ESM::MagicEffect::NoDuration);
        rec.reverseFlag("hasMagnitude", effect.mData.mFlags, ESM::MagicEffect::NoMagnitude);
        rec.flag("isAppliedOnce", effect.mData.mFlags, ESM::MagicEffect::AppliedOnce);
        rec.flag("harmful", effect.mData.mFlags, ESM::MagicEffect::Harmful);
        rec.flag("casterLinked", effect.mData.mFlags, ESM::MagicEffect::CasterLinked);
        rec.flag("nonRecastable", effect.mData.mFlags, ESM::MagicEffect::NonRecastable);
        rec.flag("hasAttribute", effect.mData.mFlags, ESM::MagicEffect::TargetAttribute);
        rec.flag("hasSkill", effect.mData.mFlags, ESM::MagicEffect::TargetSkill);
        rec.flag("onSelf", effect.mData.mFlags, ESM::MagicEffect::CastSelf);
        rec.flag("onTouch", effect.mData.mFlags, ESM::MagicEffect::CastTouch);
        rec.flag("onTarget", effect.mData.mFlags, ESM::MagicEffect::CastTarget);
        rec.flag("unreflectable", effect.mData.mFlags, ESM::MagicEffect::Unreflectable);
        rec.flag("allowsSpellmaking", effect.mData.mFlags, ESM::MagicEffect::AllowSpellmaking);
        rec.flag("allowsEnchanting", effect.mData.mFlags, ESM::MagicEffect::AllowEnchanting);
        rec.flag("negativeLight", effect.mData.mFlags, ESM::MagicEffect::NegativeLight);
        rec.assign("speed", effect.mData.mSpeed);
        rec.assign("description", effect.mDescription);
        return effect;
    }
}
