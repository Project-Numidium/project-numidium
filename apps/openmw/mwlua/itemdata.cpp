#include "itemdata.hpp"

#include "nativefunction.hpp"

#include <components/esm3/loadcrea.hpp>
#include <components/esm3/loadench.hpp>

#include "context.hpp"
#include "luamanagerimp.hpp"
#include "objectvariant.hpp"

#include "../mwbase/environment.hpp"
#include "../mwmechanics/spellutil.hpp"

#include "../mwworld/class.hpp"
#include "../mwworld/esmstore.hpp"

namespace MWLua
{
    namespace
    {
        using Index = const SelfObject::CachedStat::Index&;

        constexpr std::array properties = { "condition", "enchantmentCharge", "soul" };

        void valueErr(std::string_view prop, std::string type)
        {
            throw std::logic_error("'" + std::string(prop) + "'" + " received invalid value type (" + type + ")");
        }

        class ItemData
        {
            ObjectVariant mObject;

        public:
            ItemData(const ObjectVariant& object)
                : mObject(object)
            {
            }

            StatValue get(std::string_view prop) const
            {
                if (mObject.isSelfObject())
                {
                    SelfObject* self = mObject.asSelfObject();
                    if (auto value = self->getCachedStat({ &ItemData::setValue, std::monostate{}, prop }))
                        return *value;
                }
                return getValue(prop, mObject.ptr());
            }

            void set(const Context& context, std::string_view prop, const Native::Value& value) const
            {
                if (mObject.isGObject())
                    setValue({}, prop, mObject.ptr(), value);
                else if (mObject.isSelfObject())
                {
                    SelfObject* obj = mObject.asSelfObject();
                    obj->cacheStat(*context.mLuaManager,
                        SelfObject::CachedStat{ &ItemData::setValue, std::monostate{}, prop }, value);
                }
                else
                    throw std::runtime_error("Only global or self scripts can set the value");
            }

            static StatValue getValue(std::string_view prop, const MWWorld::Ptr& ptr)
            {
                if (prop == "condition")
                {
                    if (ptr.mRef->getType() == ESM::REC_LIGH)
                        return ptr.getClass().getRemainingUsageTime(ptr);
                    else if (ptr.getClass().hasItemHealth(ptr))
                        return ptr.getClass().getItemHealth(ptr) + ptr.getCellRef().getChargeIntRemainder();
                }
                else if (prop == "enchantmentCharge")
                {
                    const ESM::RefId& enchantmentName = ptr.getClass().getEnchantment(ptr);

                    if (enchantmentName.empty())
                        return {};

                    float charge = ptr.getCellRef().getEnchantmentCharge();
                    const auto& store = MWBase::Environment::get().getESMStore();
                    const auto* enchantment = store->get<ESM::Enchantment>().find(enchantmentName);

                    if (charge == -1) // return the full charge
                        return MWMechanics::getEnchantmentCharge(*enchantment);

                    return charge;
                }
                else if (prop == "soul")
                {
                    ESM::RefId soul = ptr.getCellRef().getSoul();
                    if (soul.empty())
                        return {};

                    return soul.serializeText();
                }

                return {};
            }

            static void setValue(Index i, std::string_view prop, const MWWorld::Ptr& ptr, const Native::Value& value)
            {
                if (prop == "condition")
                {
                    if (lua_type(value.lua, value.index) == LUA_TNUMBER)
                    {
                        float cond = value.as<float>();
                        if (ptr.mRef->getType() == ESM::REC_LIGH)
                            ptr.getClass().setRemainingUsageTime(ptr, cond);
                        else if (ptr.getClass().hasItemHealth(ptr))
                        {
                            // if the value set is less than 0, chargeInt and chargeIntRemainder is set to 0
                            ptr.getCellRef().setChargeIntRemainder(std::max(0.f, std::modf(cond, &cond)));
                            ptr.getCellRef().setCharge(std::max(0, static_cast<int>(cond)));
                        }
                    }
                    else
                        valueErr(prop, lua_typename(value.lua, lua_type(value.lua, value.index)));
                }
                else if (prop == "enchantmentCharge")
                {
                    if (lua_type(value.lua, value.index) == LUA_TNIL)
                        ptr.getCellRef().setEnchantmentCharge(-1);
                    else if (lua_type(value.lua, value.index) == LUA_TNUMBER)
                        ptr.getCellRef().setEnchantmentCharge(std::max(0.0f, value.as<float>()));
                    else
                        valueErr(prop, lua_typename(value.lua, lua_type(value.lua, value.index)));
                }
                else if (prop == "soul")
                {
                    if (lua_type(value.lua, value.index) == LUA_TNIL)
                        ptr.getCellRef().setSoul(ESM::RefId{});
                    else if (lua_type(value.lua, value.index) == LUA_TSTRING)
                    {
                        std::string_view souldId = value.as<std::string_view>();
                        ESM::RefId creature = ESM::RefId::deserializeText(souldId);
                        const auto& store = *MWBase::Environment::get().getESMStore();

                        // TODO: Add Support for NPC Souls
                        if (store.get<ESM::Creature>().search(creature))
                            ptr.getCellRef().setSoul(creature);
                        else
                            throw std::runtime_error(
                                "Cannot use non-existent creature as a soul: " + std::string(souldId));
                    }
                    else
                        valueErr(prop, lua_typename(value.lua, lua_type(value.lua, value.index)));
                }
            }
        };
    }
}

template <>
inline constexpr bool MWLua::Native::isUserdata<MWLua::ItemData> = true;

namespace MWLua
{
    void addItemDataBindings(lua_State* lua, const Context& context)
    {
        Native::bind(lua, "itemData", [](Native::Value object) -> std::optional<ItemData> {
            ObjectVariant o(object.lua, object.index);
            if (o.ptr().getClass().isItem(o.ptr()) || o.ptr().mRef->getType() == ESM::REC_LIGH)
                return ItemData(o);
            return {};
        });
        Native::Properties<ItemData> binding(lua);
        for (std::string_view prop : properties)
        {
            binding.add(
                prop, [prop](const ItemData& stat) { return stat.get(prop); },
                [context, prop](const ItemData& stat, Native::Value value) { stat.set(context, prop, value); });
        }
        binding.finish();
    }
}
