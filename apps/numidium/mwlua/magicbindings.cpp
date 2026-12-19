#include "magicbindings.hpp"

#include "nativefunction.hpp"

#include <format>

#include <components/esm3/activespells.hpp>
#include <components/esm3/loadalch.hpp>
#include <components/esm3/loadarmo.hpp>
#include <components/esm3/loadbook.hpp>
#include <components/esm3/loadclot.hpp>
#include <components/esm3/loadench.hpp>
#include <components/esm3/loadingr.hpp>
#include <components/esm3/loadmgef.hpp>
#include <components/esm3/loadspel.hpp>
#include <components/esm3/loadweap.hpp>
#include <components/lua/luastate.hpp>
#include <components/lua/util.hpp>
#include <components/misc/color.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/resource/resourcesystem.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/mechanicsmanager.hpp"
#include "../mwbase/windowmanager.hpp"
#include "../mwbase/world.hpp"
#include "../mwmechanics/activespells.hpp"
#include "../mwmechanics/actorutil.hpp"
#include "../mwmechanics/creaturestats.hpp"
#include "../mwmechanics/magiceffects.hpp"
#include "../mwmechanics/spellutil.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/datetimemanager.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/inventorystore.hpp"
#include "../mwworld/worldmodel.hpp"

#include "localscripts.hpp"
#include "luamanagerimp.hpp"
#include "magictypebindings.hpp"
#include "object.hpp"
#include "objectvariant.hpp"
#include "recordstore.hpp"
#include "types/nativerecord.hpp"

namespace MWLua
{
    template <typename Store>
    struct ActorStore
    {
        using Collection = typename Store::Collection;
        using Iterator = typename Collection::const_iterator;

        ActorStore(Native::Value actor)
            : mActor(actor.lua, actor.index)
            , mIterator()
            , mIndex(0)
        {
            if (!isActor())
                throw std::runtime_error("Actor expected");
            reset();
        }

        bool isActor() const { return !mActor.ptr().isEmpty() && mActor.ptr().getClass().isActor(); }

        bool isLObject() const { return mActor.isLObject(); }

        void reset()
        {
            mIndex = 0;
            auto* store = getStore();
            if (store)
                mIterator = store->begin();
        }

        bool isEnd() const
        {
            auto* store = getStore();
            if (store)
                return mIterator == store->end();
            return true;
        }

        void advance()
        {
            auto* store = getStore();
            if (store)
            {
                mIterator++;
                mIndex++;
            }
        }

        Store* getStore() const;

        ObjectVariant mActor;
        Iterator mIterator;
        int mIndex;
    };

    template <>
    MWMechanics::Spells* ActorStore<MWMechanics::Spells>::getStore() const
    {
        if (!isActor())
            return nullptr;
        const MWWorld::Ptr& ptr = mActor.ptr();
        return &ptr.getClass().getCreatureStats(ptr).getSpells();
    }

    template <>
    MWMechanics::MagicEffects* ActorStore<MWMechanics::MagicEffects>::getStore() const
    {
        if (!isActor())
            return nullptr;
        const MWWorld::Ptr& ptr = mActor.ptr();
        return &ptr.getClass().getCreatureStats(ptr).getMagicEffects();
    }

    template <>
    MWMechanics::ActiveSpells* ActorStore<MWMechanics::ActiveSpells>::getStore() const
    {
        if (!isActor())
            return nullptr;
        const MWWorld::Ptr& ptr = mActor.ptr();
        return &ptr.getClass().getCreatureStats(ptr).getActiveSpells();
    }

    struct ActiveEffect
    {
        MWMechanics::EffectKey key;
        MWMechanics::EffectParam param;
    };
    struct ActiveSpell
    {
        ObjectVariant mActor;
        MWMechanics::ActiveSpells::ActiveSpellParams mParams;
    };

    // class returned via 'types.Actor.spells(obj)' in Lua
    using ActorSpells = ActorStore<MWMechanics::Spells>;
    // class returned via 'types.Actor.activeEffects(obj)' in Lua
    using ActorActiveEffects = ActorStore<MWMechanics::MagicEffects>;
    // class returned via 'types.Actor.activeSpells(obj)' in Lua
    using ActorActiveSpells = ActorStore<MWMechanics::ActiveSpells>;
}

template <>
inline constexpr bool MWLua::Native::isUserdata<MWLua::ActorSpells> = true;
template <>
inline constexpr bool MWLua::Native::isUserdata<MWLua::ActorActiveSpells> = true;
template <>
inline constexpr bool MWLua::Native::isUserdata<MWLua::ActorActiveEffects> = true;
template <>
inline constexpr bool MWLua::Native::isUserdata<MWLua::ActiveSpell> = true;
template <>
inline constexpr bool MWLua::Native::isUserdata<MWLua::ActiveEffect> = true;
template <>
inline constexpr bool MWLua::Native::isUserdata<ESM::ActiveEffect> = true;

namespace MWLua
{
    static ESM::RefId toSpellId(Native::Value spellOrId)
    {
        if (const auto* value = readNativeRecord<ESM::Spell>(spellOrId.lua, spellOrId.index))
            return value->mId;
        else
            return ESM::RefId::deserializeText(spellOrId.as<std::string_view>());
    }
    static ESM::RefId toRecordId(Native::Value recordOrId)
    {
        if (const auto* spell = readNativeRecord<ESM::Spell>(recordOrId.lua, recordOrId.index))
            return spell->mId;
        else if (const auto* potion = readNativeRecord<ESM::Potion>(recordOrId.lua, recordOrId.index))
            return potion->mId;
        else if (const auto* ingredient = readNativeRecord<ESM::Ingredient>(recordOrId.lua, recordOrId.index))
            return ingredient->mId;
        else if (const auto* enchantment = readNativeRecord<ESM::Enchantment>(recordOrId.lua, recordOrId.index))
            return enchantment->mId;
        else if (const auto* armor = readNativeRecord<ESM::Armor>(recordOrId.lua, recordOrId.index))
            return armor->mId;
        else if (const auto* book = readNativeRecord<ESM::Book>(recordOrId.lua, recordOrId.index))
            return book->mId;
        else if (const auto* clothing = readNativeRecord<ESM::Clothing>(recordOrId.lua, recordOrId.index))
            return clothing->mId;
        else if (const auto* weapon = readNativeRecord<ESM::Weapon>(recordOrId.lua, recordOrId.index))
            return weapon->mId;
        else
            return ESM::RefId::deserializeText(recordOrId.as<std::string_view>());
    }

    static const ESM::Spell* toSpell(Native::Value spellOrId)
    {
        if (const auto* value = readNativeRecord<ESM::Spell>(spellOrId.lua, spellOrId.index))
            return value;
        else
        {
            auto& store = MWBase::Environment::get().getWorld()->getStore();
            auto refId = ESM::RefId::deserializeText(spellOrId.as<std::string_view>());
            return store.get<ESM::Spell>().find(refId);
        }
    }

    namespace
    {
        using namespace LuaUtil::Binding;

        struct SpellObject
        {
            const ActiveSpell& mSpell;
            bool mCaster;
        };

        void pushNativeValue(lua_State* lua, const SpellObject& ref)
        {
            const auto id = ref.mCaster ? ref.mSpell.mParams.getCaster() : ref.mSpell.mParams.getItem();
            if (id.isSet())
            {
                const auto ptr = MWBase::Environment::get().getWorldModel()->getPtr(id);
                if (!ptr.isEmpty())
                {
                    if (ref.mSpell.mActor.isGObject())
                        pushCachedObject(lua, GObject(ptr));
                    else
                        pushCachedObject(lua, LObject(ptr));
                    return;
                }
            }
            lua_pushnil(lua);
        }

        struct AppliedEffects
        {
            const ActiveSpell& mSpell;
        };

        void pushNativeValue(lua_State* lua, const AppliedEffects& ref)
        {
            lua_newtable(lua);
            int index = 1;
            for (const auto& effect : ref.mSpell.mParams.getEffects())
            {
                if (effect.mFlags & ESM::ActiveEffect::Flag_Applied)
                {
                    Native::pushUsertype(lua, effect);
                    lua_rawseti(lua, -2, index++);
                }
            }
        }

        template <class Store>
        void beginActorStore(lua_State* lua, std::string_view name)
        {
            luaL_newmetatable(lua, typeid(Store).name());
            Native::bind(lua, "__tostring", [name](const Store& store) {
                return std::string(name) + "[" + store.mActor.object().toString() + "]";
            });
        }

        template <class Store>
        void pushStoreIterator(lua_State* lua)
        {
            auto copy = Native::read<Store>(lua, 1);
            copy.reset();
            Native::pushUsertype(lua, std::move(copy));
            pushFunction<+[](lua_State* iter) -> int {
                auto& store = *static_cast<Store*>(lua_touserdata(iter, lua_upvalueindex(1)));
                while (!store.isEnd())
                {
                    if constexpr (std::is_same_v<Store, ActorActiveSpells>)
                    {
                        pushString(iter, store.mIterator->getSourceSpellId().serializeText());
                        Native::pushUsertype(iter, ActiveSpell{ store.mActor, *store.mIterator });
                        store.advance();
                        return 2;
                    }
                    else
                    {
                        const auto current = store.mIterator;
                        store.advance();
                        if (current->second.getBase() != 0 || current->second.getModifier() != 0.f)
                        {
                            pushString(iter, current->first.toString());
                            Native::pushUsertype(iter, ActiveEffect{ current->first, current->second });
                            return 2;
                        }
                    }
                }
                return 0;
            }>(lua, 1);
        }
    }

    void pushCoreMagicBindings(lua_State* lua)
    {
        lua_newtable(lua);

        // Constants
        Native::constants<ESM::RangeType>(lua, "RANGE",
            {
                { "Self", ESM::RT_Self },
                { "Touch", ESM::RT_Touch },
                { "Target", ESM::RT_Target },
            });
        Native::constants<ESM::Spell::SpellType>(lua, "SPELL_TYPE",
            {
                { "Spell", ESM::Spell::ST_Spell },
                { "Ability", ESM::Spell::ST_Ability },
                { "Blight", ESM::Spell::ST_Blight },
                { "Disease", ESM::Spell::ST_Disease },
                { "Curse", ESM::Spell::ST_Curse },
                { "Power", ESM::Spell::ST_Power },
            });
        Native::constants<ESM::Enchantment::Type>(lua, "ENCHANTMENT_TYPE",
            {
                { "CastOnce", ESM::Enchantment::Type::CastOnce },
                { "CastOnStrike", ESM::Enchantment::Type::WhenStrikes },
                { "CastOnUse", ESM::Enchantment::Type::WhenUsed },
                { "ConstantEffect", ESM::Enchantment::Type::ConstantEffect },
            });

        lua_newtable(lua);
        for (int i = 0; i < ESM::MagicEffect::Length; ++i)
        {
            std::string_view name = ESM::MagicEffect::indexToName(i);
            Native::push(lua, name);
            Native::push(lua, ESM::MagicEffect::indexToRefId(i));
            lua_rawset(lua, -3);
        }

        LuaUtil::wrapReadOnly(lua, true);
        lua_setfield(lua, -2, "EFFECT_TYPE");

        // Spell store
        lua_newtable(lua);
        addRecordFunctionBinding<ESM::Spell>(lua);
        Types::addDraftFunction<tableToSpell>(lua);
        LuaUtil::wrapReadOnly(lua);
        lua_setfield(lua, -2, "spells");

        // Enchantment store
        lua_newtable(lua);
        addRecordFunctionBinding<ESM::Enchantment>(lua);
        Types::addDraftFunction<tableToEnchantment>(lua);
        LuaUtil::wrapReadOnly(lua);
        lua_setfield(lua, -2, "enchantments");

        // MagicEffect store
        lua_newtable(lua);
        addRecordFunctionBinding<ESM::MagicEffect>(lua);
        LuaUtil::wrapReadOnly(lua);
        lua_setfield(lua, -2, "effects");
        const auto* magicEffectStore = &MWBase::Environment::get().getWorld()->getStore().get<ESM::MagicEffect>();

        // Spell record
        addSpellBindings(lua);

        // Enchantment record
        addEnchantmentBindings(lua);

        // Effect params
        addEffectParamsBindings(lua);

        // MagicEffect record
        addMagicEffectType(lua);

        Native::Properties<ESM::ActiveEffect> activeSpellEffectT(lua);
        activeSpellEffectT.setMeta("__tostring", [](const ESM::ActiveEffect& self) {
            return std::format("ActiveSpellEffect[{}]", self.mEffectId.toDebugString());
        });
        activeSpellEffectT.add("id", [](const ESM::ActiveEffect& self) -> ESM::RefId { return self.mEffectId; });
        activeSpellEffectT.add("index", [](const ESM::ActiveEffect& self) -> int { return self.mEffectIndex; });
        activeSpellEffectT.add("name", [](const ESM::ActiveEffect& self) -> std::string {
            return MWMechanics::EffectKey(self.mEffectId, self.getSkillOrAttribute()).toString();
        });
        activeSpellEffectT.add(
            "affectedSkill", [magicEffectStore](const ESM::ActiveEffect& self) -> std::optional<std::string> {
                auto* rec = magicEffectStore->find(self.mEffectId);
                if (rec->mData.mFlags & ESM::MagicEffect::TargetSkill)
                    return self.getSkillOrAttribute().serializeText();
                else
                    return std::nullopt;
            });
        activeSpellEffectT.add(
            "affectedAttribute", [magicEffectStore](const ESM::ActiveEffect& self) -> std::optional<std::string> {
                auto* rec = magicEffectStore->find(self.mEffectId);
                if (rec->mData.mFlags & ESM::MagicEffect::TargetAttribute)
                    return self.getSkillOrAttribute().serializeText();
                else
                    return std::nullopt;
            });
        activeSpellEffectT.add(
            "magnitudeThisFrame", [magicEffectStore](const ESM::ActiveEffect& self) -> std::optional<float> {
                auto* rec = magicEffectStore->find(self.mEffectId);
                if (rec->mData.mFlags & ESM::MagicEffect::Flags::NoMagnitude)
                    return std::nullopt;
                return self.mMagnitude;
            });
        activeSpellEffectT.add(
            "minMagnitude", [magicEffectStore](const ESM::ActiveEffect& self) -> std::optional<float> {
                auto* rec = magicEffectStore->find(self.mEffectId);
                if (rec->mData.mFlags & ESM::MagicEffect::Flags::NoMagnitude)
                    return std::nullopt;
                return self.mMinMagnitude;
            });
        activeSpellEffectT.add(
            "maxMagnitude", [magicEffectStore](const ESM::ActiveEffect& self) -> std::optional<float> {
                auto* rec = magicEffectStore->find(self.mEffectId);
                if (rec->mData.mFlags & ESM::MagicEffect::Flags::NoMagnitude)
                    return std::nullopt;
                return self.mMaxMagnitude;
            });
        activeSpellEffectT.add(
            "durationLeft", [magicEffectStore](const ESM::ActiveEffect& self) -> std::optional<float> {
                // Permanent/constant effects, abilities, etc. will have a negative duration
                if (self.mDuration < 0)
                    return std::nullopt;
                auto* rec = magicEffectStore->find(self.mEffectId);
                if (rec->mData.mFlags & ESM::MagicEffect::Flags::NoDuration)
                    return std::nullopt;
                return self.mTimeLeft;
            });
        activeSpellEffectT.add("duration", [magicEffectStore](const ESM::ActiveEffect& self) -> std::optional<float> {
            // Permanent/constant effects, abilities, etc. will have a negative duration
            if (self.mDuration < 0)
                return std::nullopt;
            auto* rec = magicEffectStore->find(self.mEffectId);
            if (rec->mData.mFlags & ESM::MagicEffect::Flags::NoDuration)
                return std::nullopt;
            return self.mDuration;
        });

        activeSpellEffectT.finish();
        Native::Properties<ActiveSpell> activeSpellT(lua);
        activeSpellT.setMeta("__tostring", [](const ActiveSpell& activeSpell) {
            return "ActiveSpellParams[" + activeSpell.mParams.getSourceSpellId().serializeText() + "]";
        });
        activeSpellT.add("name",
            [](const ActiveSpell& activeSpell) -> std::string_view { return activeSpell.mParams.getDisplayName(); });
        activeSpellT.add("id", [](const ActiveSpell& activeSpell) -> std::string {
            return activeSpell.mParams.getSourceSpellId().serializeText();
        });
        activeSpellT.add("item", [](const ActiveSpell& spell) { return SpellObject{ spell, false }; });
        activeSpellT.add("caster", [](const ActiveSpell& spell) { return SpellObject{ spell, true }; });
        activeSpellT.add("effects", [](const ActiveSpell& spell) { return AppliedEffects{ spell }; });
        activeSpellT.add("fromEquipment", [](const ActiveSpell& activeSpell) -> bool {
            return activeSpell.mParams.hasFlag(ESM::ActiveSpells::Flag_Equipment);
        });
        activeSpellT.add("temporary", [](const ActiveSpell& activeSpell) -> bool {
            return activeSpell.mParams.hasFlag(ESM::ActiveSpells::Flag_Temporary);
        });
        activeSpellT.add("affectsBaseValues", [](const ActiveSpell& activeSpell) -> bool {
            return activeSpell.mParams.hasFlag(ESM::ActiveSpells::Flag_AffectsBaseValues);
        });
        activeSpellT.add("stackable", [](const ActiveSpell& activeSpell) -> bool {
            return activeSpell.mParams.hasFlag(ESM::ActiveSpells::Flag_Stackable);
        });
        activeSpellT.add("activeSpellId", [](const ActiveSpell& activeSpell) -> std::string {
            return activeSpell.mParams.getActiveSpellId().serializeText();
        });

        activeSpellT.finish();
        Native::Properties<ActiveEffect> activeEffectT(lua);

        activeEffectT.setMeta("__tostring",
            [](const ActiveEffect& self) { return std::format("ActiveEffect[{}]", self.key.mId.toDebugString()); });
        activeEffectT.add("id", [](const ActiveEffect& self) -> ESM::RefId { return self.key.mId; });
        activeEffectT.add("name", [](const ActiveEffect& self) -> std::string { return self.key.toString(); });

        activeEffectT.add("affectedSkill", [magicEffectStore](const ActiveEffect& self) -> std::optional<std::string> {
            auto* rec = magicEffectStore->find(self.key.mId);
            if (rec->mData.mFlags & ESM::MagicEffect::TargetSkill)
                return self.key.mArg.serializeText();
            return std::nullopt;
        });
        activeEffectT.add(
            "affectedAttribute", [magicEffectStore](const ActiveEffect& self) -> std::optional<std::string> {
                auto* rec = magicEffectStore->find(self.key.mId);
                if (rec->mData.mFlags & ESM::MagicEffect::TargetAttribute)
                    return self.key.mArg.serializeText();
                return std::nullopt;
            });

        activeEffectT.add("magnitude", [](const ActiveEffect& self) { return self.param.getMagnitude(); });
        activeEffectT.add("magnitudeBase", [](const ActiveEffect& self) { return self.param.getBase(); });
        activeEffectT.add("magnitudeModifier", [](const ActiveEffect& self) { return self.param.getModifier(); });

        activeEffectT.finish();
        LuaUtil::wrapReadOnly(lua);
    }

    // Override the effect's magnitude range and duration, keeping unspecified values.
    static void applyEffectParams(ESM::ENAMstruct& effect, const Native::Table& params)
    {
        effect.mMagnMin = params.get_or<int32_t>("magnitudeMin", effect.mMagnMin);
        effect.mMagnMax = params.get_or<int32_t>("magnitudeMax", effect.mMagnMax);
        effect.mDuration = std::max(params.get_or<int32_t>("duration", effect.mDuration), 0);
    }

    static std::pair<std::string_view, std::vector<ESM::IndexedENAMstruct>> getNameAndMagicEffects(
        ESM::RefId id, const Native::Table& effects)
    {
        const MWWorld::ESMStore& esmStore = *MWBase::Environment::get().getESMStore();

        auto getEffects = [&](const ESM::EffectList& effectList) {
            std::vector<ESM::IndexedENAMstruct> enams;
            effects.forEach([&](Native::Value, Native::Value entry) {
                if (!lua_istable(entry.lua, entry.index))
                {
                    enams.push_back(effectList.mList.at(entry.as<int32_t>()));
                    return;
                }
                const auto params = entry.as<Native::Table>();
                auto& enam = enams.emplace_back(effectList.mList.at(params.get<int32_t>("index")));
                applyEffectParams(enam.mData, params);
            });
            return enams;
        };

        auto getNameAndEffects = [&](auto* record) {
            return std::pair<std::string_view, std::vector<ESM::IndexedENAMstruct>>(
                record->mName, getEffects(record->mEffects));
        };
        auto getNameAndEffectsEnch = [&](auto* record) {
            auto* enchantment = esmStore.get<ESM::Enchantment>().find(record->mEnchant);
            return std::pair<std::string_view, std::vector<ESM::IndexedENAMstruct>>(
                record->mName, getEffects(enchantment->mEffects));
        };
        switch (esmStore.find(id))
        {
            case ESM::REC_ALCH:
                return getNameAndEffects(esmStore.get<ESM::Potion>().find(id));
            case ESM::REC_INGR:
            {
                // Ingredient records do not specify magnitudes or durations.
                const ESM::Ingredient* ingredient = esmStore.get<ESM::Ingredient>().find(id);
                std::vector<ESM::IndexedENAMstruct> enams;
                effects.forEach([&](Native::Value, Native::Value entry) {
                    if (!lua_istable(entry.lua, entry.index))
                        throw std::runtime_error("Ingredient effects must be specified as tables");
                    const auto params = entry.as<Native::Table>();
                    int32_t index = params.get<int32_t>("index");
                    auto effect = MWMechanics::getIngredientEffect(ingredient, index);
                    if (!effect)
                        throw std::runtime_error("Ingredient has no effect at index " + std::to_string(index));
                    applyEffectParams(effect->mData, params);
                    enams.push_back(*effect);
                });
                return { ingredient->mName, std::move(enams) };
            }
            case ESM::REC_ARMO:
                return getNameAndEffectsEnch(esmStore.get<ESM::Armor>().find(id));
            case ESM::REC_BOOK:
                return getNameAndEffectsEnch(esmStore.get<ESM::Book>().find(id));
            case ESM::REC_CLOT:
                return getNameAndEffectsEnch(esmStore.get<ESM::Clothing>().find(id));
            case ESM::REC_WEAP:
                return getNameAndEffectsEnch(esmStore.get<ESM::Weapon>().find(id));
            default:
                // esmStore.find doesn't find REC_SPELs
            case ESM::REC_SPEL:
                return getNameAndEffects(esmStore.get<ESM::Spell>().find(id));
        }
    }

    void addActorMagicBindings(lua_State* lua, const Context& context)
    {
        const MWWorld::Store<ESM::Spell>* spellStore
            = &MWBase::Environment::get().getWorld()->getStore().get<ESM::Spell>();

        Native::bind(lua, "spells", [](Native::Value object) { return ActorSpells{ object }; });
        Native::bind(lua, "activeSpells", [](Native::Value object) { return ActorActiveSpells{ object }; });
        Native::bind(lua, "activeEffects", [](Native::Value object) { return ActorActiveEffects{ object }; });

        setFunction<+[](lua_State* state) -> int {
            const auto& o = Native::read<Object>(state, 1);
            const MWWorld::Ptr& ptr = o.ptr();
            const MWWorld::Class& cls = ptr.getClass();
            if (!cls.isActor())
                throw std::runtime_error("Actor expected");
            ESM::RefId spellId;
            if (ptr == MWBase::Environment::get().getWorld()->getPlayerPtr())
                spellId = MWBase::Environment::get().getWindowManager()->getSelectedSpell();
            else
                spellId = cls.getCreatureStats(ptr).getSpells().getSelectedSpell();
            const auto& store = MWBase::Environment::get().getWorld()->getStore().get<ESM::Spell>();
            pushRecord(state, spellId.empty() ? nullptr : store.find(spellId));
            return 1;
        }>(lua, "getSelectedSpell");
        Native::bind(lua, "setSelectedSpell", [context, spellStore](const SelfObject& o, Native::Value spellOrId) {
            const MWWorld::Ptr& ptr = o.ptr();
            const MWWorld::Class& cls = ptr.getClass();
            if (!cls.isActor())
                throw std::runtime_error("Actor expected");
            ESM::RefId spellId;
            if (!spellOrId.isNil())
            {
                spellId = toSpellId(spellOrId);
                const ESM::Spell* spell = spellStore->find(spellId);
                if (spell->mData.mType != ESM::Spell::ST_Spell && spell->mData.mType != ESM::Spell::ST_Power)
                    throw std::runtime_error("Ability or disease can not be casted: " + spellId.toDebugString());
            }
            context.mLuaManager->addAction([obj = Object(ptr), spellId]() {
                const MWWorld::Ptr& objPtr = obj.ptr();
                auto& stats = objPtr.getClass().getCreatureStats(objPtr);

                // We need to deselect any enchant items before we can select a spell otherwise the item will be
                // reselected
                const auto resetEnchantItem = [&]() {
                    MWWorld::ContainerStore& inventory = objPtr.getClass().getContainerStore(objPtr);
                    inventory.setSelectedEnchantItem(inventory.end());
                };

                if (spellId.empty())
                {
                    resetEnchantItem();
                    if (objPtr == MWBase::Environment::get().getWorld()->getPlayerPtr())
                        MWBase::Environment::get().getWindowManager()->unsetSelectedSpell();
                    else
                        stats.getSpells().setSelectedSpell(ESM::RefId());
                    return;
                }
                if (!stats.getSpells().hasSpell(spellId))
                    throw std::runtime_error("Actor doesn't know spell " + spellId.toDebugString());

                resetEnchantItem();
                if (objPtr == MWBase::Environment::get().getWorld()->getPlayerPtr())
                {
                    int chance = static_cast<int>(MWMechanics::getSpellSuccessChance(spellId, objPtr));
                    MWBase::Environment::get().getWindowManager()->setSelectedSpell(spellId, chance);
                }
                else
                    stats.getSpells().setSelectedSpell(spellId);
            });
        });

        Native::bind(lua, "clearSelectedCastable", [context](const SelfObject& o) {
            if (!o.ptr().getClass().isActor())
                throw std::runtime_error("Actor expected");
            context.mLuaManager->addAction([obj = Object(o.ptr())]() {
                const MWWorld::Ptr& ptr = obj.ptr();
                auto& stats = ptr.getClass().getCreatureStats(ptr);
                MWWorld::ContainerStore& inventory = ptr.getClass().getContainerStore(ptr);
                inventory.setSelectedEnchantItem(inventory.end());
                if (ptr == MWBase::Environment::get().getWorld()->getPlayerPtr())
                    MWBase::Environment::get().getWindowManager()->unsetSelectedSpell();
                else
                    stats.getSpells().setSelectedSpell(ESM::RefId());
            });
        });

        beginActorStore<ActorSpells>(lua, "ActorSpells");
        Native::bind(lua, "__len", [](const ActorSpells& spells) -> size_t {
            const auto* store = spells.getStore();
            return store ? store->count() : 0;
        });
        setArrayIteration(lua);
        lua_newtable(lua);
        // types.Actor.spells(o):add(id)
        Native::bind(lua, "add", [context](const ActorSpells& spells, Native::Value spellOrId) {
            if (spells.mActor.isLObject())
                throw std::runtime_error("Local scripts can modify only spells of the actor they are attached to.");
            context.mLuaManager->addAction([obj = spells.mActor.object(), spell = toSpell(spellOrId)]() {
                const MWWorld::Ptr& ptr = obj.ptr();
                if (ptr.getClass().isActor())
                    ptr.getClass().getCreatureStats(ptr).getSpells().add(spell, false);
            });
        });

        // types.Actor.spells(o):remove(id)
        Native::bind(lua, "remove", [context](const ActorSpells& spells, Native::Value spellOrId) {
            if (spells.mActor.isLObject())
                throw std::runtime_error("Local scripts can modify only spells of the actor they are attached to.");
            context.mLuaManager->addAction([obj = spells.mActor.object(), spell = toSpell(spellOrId)]() {
                const MWWorld::Ptr& ptr = obj.ptr();
                if (ptr.getClass().isActor())
                    ptr.getClass().getCreatureStats(ptr).getSpells().remove(spell, false);
            });
        });

        // types.Actor.spells(o):clear()
        Native::bind(lua, "clear", [context](const ActorSpells& spells) {
            if (spells.mActor.isLObject())
                throw std::runtime_error("Local scripts can modify only spells of the actor they are attached to.");
            context.mLuaManager->addAction([obj = spells.mActor.object()]() {
                const MWWorld::Ptr& ptr = obj.ptr();
                if (ptr.getClass().isActor())
                    ptr.getClass().getCreatureStats(ptr).getSpells().clear();
            });
        });

        // types.Actor.spells(o):canUsePower()
        Native::bind(lua, "canUsePower", [](const ActorSpells& spells, Native::Value spellOrId) -> bool {
            auto* spell = toSpell(spellOrId);
            if (auto* store = spells.getStore())
                return store->canUsePower(spell);
            return false;
        });

        setFunction<+[](lua_State* state) -> int {
            const auto& owner = Native::read<ActorSpells>(state, 1);
            const auto* store = owner.getStore();
            const ESM::Spell* spell = nullptr;
            if (lua_type(state, 2) == LUA_TSTRING)
            {
                lua_pushvalue(state, 2);
                lua_rawget(state, lua_upvalueindex(1));
                if (!lua_isnil(state, -1))
                    return 1;
                lua_pop(state, 1);
                const auto& records = MWBase::Environment::get().getWorld()->getStore().get<ESM::Spell>();
                spell = records.search(ESM::RefId::deserializeText(checkString(state, 2)));
                if (spell && (!store || !store->hasSpell(spell)))
                    spell = nullptr;
            }
            else if (store)
            {
                if (const auto index = collectionIndex(state, 2, store->count()))
                    spell = store->at(*index);
            }
            pushRecord(state, spell);
            return 1;
        }>(lua, "__index", 1);
        lua_pop(lua, 1);

        beginActorStore<ActorActiveSpells>(lua, "ActorActiveSpells");
        setFunction<+[](lua_State* state) -> int {
            pushStoreIterator<ActorActiveSpells>(state);
            return 1;
        }>(lua, "__pairs");
        lua_newtable(lua);
        // types.Actor.activeSpells(o):isSpellActive(id)
        Native::bind(lua, "isSpellActive", [](const ActorActiveSpells& activeSpells, Native::Value recordOrId) -> bool {
            if (auto* store = activeSpells.getStore())
            {
                auto id = toRecordId(recordOrId);
                return store->isSpellActive(id) || store->isEnchantmentActive(id);
            }
            return false;
        });

        // types.Actor.activeSpells(o):getByActiveSpellId(id)
        Native::bind(lua, "getByActiveSpellId",
            [](const ActorActiveSpells& activeSpells, const std::string_view idStr) -> std::optional<ActiveSpell> {
                if (auto* store = activeSpells.getStore())
                {
                    auto it = store->getActiveSpellById(ESM::RefId::deserializeText(idStr));
                    if (it != store->end())
                    {
                        return ActiveSpell{ activeSpells.mActor, *it };
                    }
                }
                return std::nullopt;
            });

        // types.Actor.activeSpells(o):remove(id)
        Native::bind(lua, "remove", [context](const ActorActiveSpells& spells, std::string_view idStr) {
            if (spells.isLObject())
                throw std::runtime_error("Local scripts can modify effect only on the actor they are attached to.");

            context.mLuaManager->addAction([spells = spells, id = ESM::RefId::deserializeText(idStr)]() {
                if (auto* store = spells.getStore())
                {
                    auto it = store->getActiveSpellById(id);
                    if (it != store->end())
                    {
                        if (it->hasFlag(ESM::ActiveSpells::Flag_Temporary))
                            store->removeEffectsByActiveSpellId(spells.mActor.ptr(), id);
                        else
                            throw std::runtime_error("Can only remove temporary effects.");
                    }
                }
            });
        });

        // types.Actor.activeSpells(o):add(options)
        Native::bind(lua, "add", [context](const ActorActiveSpells& spells, const Native::Table& options) {
            if (spells.isLObject())
                throw std::runtime_error("Local scripts can modify effect only on the actor they are attached to.");
            if (auto* store = spells.getStore())
            {
                ESM::RefId id = ESM::RefId::deserializeText(options.get<std::string_view>("id"));
                std::optional<Object> item = options.get<std::optional<Object>>("item");
                ESM::RefNum itemId;
                if (item)
                    itemId = item->id();
                std::optional<Object> caster = options.get<std::optional<Object>>("caster");
                bool stackable = options.get_or("stackable", false);
                bool ignoreReflect = options.get_or("ignoreReflect", false);
                bool ignoreSpellAbsorption = options.get_or("ignoreSpellAbsorption", false);
                bool ignoreResistances = options.get_or("ignoreResistances", false);
                StackGuard stack(options.lua);
                lua_getfield(options.lua, options.index, "effects");
                const Native::Table effects(options.lua, -1);
                if (effects.empty())
                    throw std::runtime_error("Error: Parameter 'effects': cannot be an empty list/table");
                const MWWorld::ESMStore& esmStore = *MWBase::Environment::get().getESMStore();
                auto [name, enams] = getNameAndMagicEffects(id, effects);
                name = options.get_or<std::string_view>("name", name);

                MWWorld::Ptr casterPtr;
                if (caster)
                    casterPtr = caster->ptrOrEmpty();
                bool casterIsPlayer = casterPtr == MWMechanics::getPlayer();
                bool targetIsPlayer = spells.mActor.ptr() == MWMechanics::getPlayer();

                bool affectsHealth = false;
                MWMechanics::ActiveSpells::ActiveSpellParams params(casterPtr, id, name, itemId);
                params.setFlag(ESM::ActiveSpells::Flag_Lua);
                params.setFlag(ESM::ActiveSpells::Flag_Temporary);
                if (stackable)
                    params.setFlag(ESM::ActiveSpells::Flag_Stackable);
                params.setActiveSpellId(MWBase::Environment::get().getESMStore()->generateId());

                for (const ESM::IndexedENAMstruct& enam : enams)
                {
                    const ESM::MagicEffect* mgef = esmStore.get<ESM::MagicEffect>().find(enam.mData.mEffectID);
                    MWMechanics::ActiveSpells::ActiveEffect effect;
                    effect.mEffectId = enam.mData.mEffectID;
                    effect.mArg = MWMechanics::EffectKey(enam.mData).mArg;
                    effect.mMagnitude = 0.f;
                    effect.mMinMagnitude = static_cast<float>(enam.mData.mMagnMin);
                    effect.mMaxMagnitude = static_cast<float>(enam.mData.mMagnMax);
                    effect.mEffectIndex = static_cast<int32_t>(enam.mIndex);
                    effect.mFlags = ESM::ActiveEffect::Flag_None;
                    if (ignoreReflect)
                        effect.mFlags |= ESM::ActiveEffect::Flag_Ignore_Reflect;
                    if (ignoreSpellAbsorption)
                        effect.mFlags |= ESM::ActiveEffect::Flag_Ignore_SpellAbsorption;
                    if (ignoreResistances)
                        effect.mFlags |= ESM::ActiveEffect::Flag_Ignore_Resistances;

                    bool hasDuration = !(mgef->mData.mFlags & ESM::MagicEffect::NoDuration);
                    effect.mDuration = hasDuration ? static_cast<float>(enam.mData.mDuration) : 1.f;

                    effect.mTimeLeft = effect.mDuration;
                    params.getEffects().emplace_back(effect);

                    affectsHealth = affectsHealth || mgef->mData.mFlags & ESM::MagicEffect::Harmful
                        || effect.mEffectId == ESM::MagicEffect::RestoreHealth;
                }
                store->addSpell(params);
                if (affectsHealth && casterIsPlayer && !targetIsPlayer)
                {
                    context.mLuaManager->addAction([enemy = spells.mActor.object()]() {
                        // If player is attempting to cast a harmful spell on or is healing a living target, show
                        // the target's HP bar.
                        MWBase::Environment::get().getWindowManager()->setEnemy(enemy.ptr());
                    });
                }

                // Need to update UI explicitly in case game is currently paused
                if (targetIsPlayer && MWBase::Environment::get().getWorld()->getTimeManager()->isPaused())
                {
                    context.mLuaManager->addAction([]() {
                        MWBase::Environment::get().getMechanicsManager()->updateMagicEffects(MWMechanics::getPlayer());
                        MWBase::Environment::get().getWindowManager()->updateSpellWindow();
                    });
                }

                return params.getActiveSpellId();
            }
            return ESM::RefId();
        });

        lua_setfield(lua, -2, "__index");
        lua_pop(lua, 1);

        beginActorStore<ActorActiveEffects>(lua, "ActorActiveEffects");
        setFunction<+[](lua_State* state) -> int {
            pushStoreIterator<ActorActiveEffects>(state);
            return 1;
        }>(lua, "__pairs");
        lua_newtable(lua);

        auto getEffectKey
            = [](std::string_view idStr, std::optional<std::string_view> argStr) -> MWMechanics::EffectKey {
            auto id = ESM::RefId::deserializeText(idStr);
            auto* rec = MWBase::Environment::get().getWorld()->getStore().get<ESM::MagicEffect>().find(id);

            MWMechanics::EffectKey key = MWMechanics::EffectKey(id);

            if (argStr.has_value()
                && (rec->mData.mFlags & (ESM::MagicEffect::TargetAttribute | ESM::MagicEffect::TargetSkill)))
            {
                // MWLua exposes attributes and skills as strings, so we have to convert them back to IDs here
                if (rec->mData.mFlags & ESM::MagicEffect::TargetAttribute)
                {
                    ESM::RefId attribute = ESM::RefId::deserializeText(argStr.value());
                    key = MWMechanics::EffectKey(id, attribute);
                }

                if (rec->mData.mFlags & ESM::MagicEffect::TargetSkill)
                {
                    ESM::RefId skill = ESM::RefId::deserializeText(argStr.value());
                    key = MWMechanics::EffectKey(id, skill);
                }
            }

            return key;
        };

        // types.Actor.activeEffects(o):getEffect(id, ?arg)
        Native::bind(lua, "getEffect",
            [getEffectKey](const ActorActiveEffects& effects, std::string_view idStr,
                std::optional<std::string_view> argStr) -> std::optional<ActiveEffect> {
                if (!effects.isActor())
                    return std::nullopt;

                MWMechanics::EffectKey key = getEffectKey(idStr, argStr);

                if (auto* store = effects.getStore())
                    if (auto effect = store->get(key))
                        return ActiveEffect{ key, effect.value() };
                return ActiveEffect{ key, MWMechanics::EffectParam() };
            });

        // types.Actor.activeEffects(o):removeEffect(id, ?arg)
        Native::bind(lua, "remove",
            [getEffectKey, context](
                const ActorActiveEffects& effects, std::string_view idStr, std::optional<std::string_view> argStr) {
                if (!effects.isActor())
                    return;

                if (effects.isLObject())
                    throw std::runtime_error("Local scripts can modify effect only on the actor they are attached to.");

                MWMechanics::EffectKey key = getEffectKey(idStr, argStr);

                context.mLuaManager->addAction([key, effects]() {
                    // Note that, although this is member method of ActorActiveEffects and we are removing an effect
                    // (not a spell), we still need to use the active spells store to purge this effect from active
                    // spells.
                    const auto& ptr = effects.mActor.ptr();

                    auto& activeSpells = ptr.getClass().getCreatureStats(ptr).getActiveSpells();
                    activeSpells.purgeEffect(ptr, key.mId, key.mArg);
                });
            });

        // types.Actor.activeEffects(o):set(value, id, ?arg)
        Native::bind(lua, "set",
            [getEffectKey](const ActorActiveEffects& effects, int value, std::string_view idStr,
                std::optional<std::string_view> argStr) {
                if (!effects.isActor())
                    return;

                if (effects.isLObject())
                    throw std::runtime_error("Local scripts can modify effect only on the actor they are attached to.");

                MWMechanics::EffectKey key = getEffectKey(idStr, argStr);
                int currentValue = static_cast<int>(effects.getStore()->getOrDefault(key).getMagnitude());
                effects.getStore()->modifyBase(key, value - currentValue);
            });

        // types.Actor.activeEffects(o):modify(value, id, ?arg)
        Native::bind(lua, "modify",
            [getEffectKey](const ActorActiveEffects& effects, int value, std::string_view idStr,
                std::optional<std::string_view> argStr) {
                if (!effects.isActor())
                    return;

                if (effects.isLObject())
                    throw std::runtime_error("Local scripts can modify effect only on the actor they are attached to.");

                MWMechanics::EffectKey key = getEffectKey(idStr, argStr);
                effects.getStore()->modifyBase(key, value);
            });
        lua_setfield(lua, -2, "__index");
        lua_pop(lua, 1);
    }
}
