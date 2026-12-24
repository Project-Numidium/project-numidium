#include "commerce.hpp"
#include "crafting.hpp"
#include "datatypes/math.hpp"
#include "inventory.hpp"
#include "morrowindrecords.hpp"
#include "recordservice.hpp"
#include "worldbindings.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <luav2/activationrules.hpp>
#include <luav2/timerules.hpp>

namespace LuaV2
{
    using namespace LuaUtil::Binding;
    namespace
    {
        int prepare(lua_State* lua);
        int settle(lua_State* lua);
        int exchange(lua_State* lua);
        int stat(lua_State* lua);
        int training(lua_State* lua);
        int services(lua_State* lua);
        int setting(lua_State* lua);
        constexpr std::string_view gold = "record:gold_001";

        WorldBindings& view(lua_State* lua)
        {
            return *static_cast<WorldBindings*>(lua_touserdata(lua, lua_upvalueindex(1)));
        }
    }

    // These operations are only passed to the trusted SERVER rules.
    void pushCommerce(lua_State* lua, WorldBindings& bindings)
    {
        loadText(lua, sTes3Commerce, "morrowind/commerce.lua");
        lua_newtable(lua);
        const int operations = lua_gettop(lua);
        lua_pushlightuserdata(lua, &bindings);
        setFunction<prepare>(lua, "Prepare", 1);
        lua_pushlightuserdata(lua, &bindings);
        setFunction<settle>(lua, "Settle", 1);
        lua_pushlightuserdata(lua, &bindings);
        setFunction<exchange>(lua, "Exchange", 1);
        lua_pushlightuserdata(lua, &bindings);
        setFunction<stat>(lua, "Stat", 1);
        lua_pushlightuserdata(lua, &bindings);
        setFunction<training>(lua, "Training", 1);
        lua_pushlightuserdata(lua, &bindings);
        setFunction<services>(lua, "Services", 1);
        lua_pushlightuserdata(lua, &bindings);
        setFunction<setting>(lua, "Setting", 1);
        registerCrafting(lua, bindings);
        loadText(lua, sMagicRules, "morrowind/magic_rules.lua");
        call(lua, 0, 1);
        lua_setfield(lua, operations, "MagicRules");
        loadText(lua, sTes3Crafting, "morrowind/crafting.lua");
        lua_pushvalue(lua, operations);
        lua_getfield(lua, operations, "MagicRules");
        bindings.mCrime.push(lua);
        call(lua, 3, 1);
        bindings.mCrime.push(lua);
        loadText(lua, sTes3Barter, "morrowind/dialogue/barter.lua");
        lua_pushvalue(lua, operations);
        bindings.mCrime.push(lua);
        bindings.mInventoryService.push(lua);
        constexpr const RecordType* records[]{ &MorrowindRecords::Skill, &MorrowindRecords::Creature,
            &MorrowindRecords::MagicEffect, &MorrowindRecords::GameSetting };
        RecordService::pushCollections(lua, bindings, records);
        loadText(lua, sTes3BarterStock, "morrowind/barter_stock.lua");
        call(lua, 0, 1);
        lua_getfield(lua, operations, "MagicRules");
        call(lua, 6, 1);
        const int barter = lua_gettop(lua);
        loadText(lua, sTes3ServiceOffers, "morrowind/dialogue/service_offers.lua");
        lua_pushvalue(lua, operations);
        bindings.mCrime.push(lua);
        lua_pushvalue(lua, barter);
        loadText(lua, sTes3CellNames, "morrowind/cell_names.lua");
        call(lua, 0, 1);
        bindings.mReplicationService.push(lua);
        call(lua, 5, 1);
        call(lua, 5, 1);
    }

    void InventorySystem::applyTraining(const ObjectPtr& actor) const
    {
        mWorld.invalidateStats(actor);
        const auto bag = mWorld.find("inventory:" + actor->mState.mId);
        if (!bag || !catalog().mActors.contains("record:player"))
            return;
        const auto& skills = catalog().mActors.at("record:player").mSkills;
        for (const auto* name : { "Athletics", "Acrobatics" })
        {
            const auto bonus = bag->mPrivate.find(std::string("Skill:") + name);
            if (bonus != bag->mPrivate.end() && skills.contains(name))
                mWorld.setAttribute(actor, name, baseStat(actor, name, skills.at(name)) + std::get<double>(bonus->second), true);
        }
    }

    void InventorySystem::prepareMerchant(const ObjectPtr& target)
    {
        const auto bag = mWorld.find("inventory:" + target->mState.mId);
        if (!bag)
            return;
        resolve(bag, 1);
        if (!catalog().mActors.contains(target->mState.mRecord))
        {
            bag->mPrivate.try_emplace("GoldPool", 0.0);
            return;
        }
        const auto& merchant = catalog().mActors.at(target->mState.mRecord);
        bag->mPrivate.try_emplace("GoldPool", double(merchant.mGold));
        for (const auto& [id, amount] : merchant.mRestock)
        {
            if (!isItemRecord(id))
                continue;
            std::uint64_t stocked = 0;
            for (const auto& [key, item] : mWorld.objects())
                if (item->mState.mParent == bag->mState.mId && item->mState.mRecord == id && item->mState.mStack)
                    stocked += item->mState.mStack->mCount;
            if (stocked >= amount)
                continue;
            auto state = prototype(id);
            state.mId = allocateId();
            state.mParent = bag->mState.mId;
            state.mStack->mCount = static_cast<unsigned>(amount - stocked);
            restore(std::move(state));
        }
    }

    bool InventorySystem::stagePayment(
        Transaction& transaction, const ObjectPtr& customer, const ObjectPtr& merchant, int price)
    {
        const auto pool = merchant->mPrivate.find("GoldPool");
        if (pool == merchant->mPrivate.end() || !std::holds_alternative<double>(pool->second))
            return false;
        const auto balance = std::get<double>(pool->second) + price;
        if (!(balance >= 0 && balance <= INT32_MAX))
            return false;
        auto privateData = merchant->mPrivate;
        privateData["GoldPool"] = balance;
        transaction.mWrites.emplace_back(merchant->mState, std::move(privateData));
        transaction.mTouched.insert(merchant->mState.mId);
        transaction.mTouched.insert(customer->mState.mId);
        if (price < 0)
        {
            if (!isItemRecord(std::string(gold)))
                return false;
            auto payment = prototype(std::string(gold));
            payment.mParent = customer->mState.mId;
            payment.mId = allocateId();
            payment.mStack->mCount = static_cast<unsigned>(-price);
            transaction.mWrites.emplace_back(std::move(payment), Attributes{});
            return true;
        }
        auto due = static_cast<unsigned>(price);
        for (const auto& [id, item] : mWorld.objects())
        {
            if (!due)
                break;
            const auto& state = item->mState;
            if (state.mParent != customer->mState.mId || state.mRecord != gold || !state.mStack
                || !state.mStack->mSlot.empty() || !state.mStack->mScript.empty())
                continue;
            const auto paid = std::min(due, state.mStack->mCount);
            due -= paid;
            if (paid == state.mStack->mCount)
                transaction.mRemovals.push_back(id);
            else
            {
                auto change = state;
                change.mStack->mCount -= paid;
                ++change.mRevision;
                transaction.mWrites.emplace_back(std::move(change), item->mPrivate);
            }
        }
        return !due;
    }

    bool InventorySystem::exchange(const ObjectPtr& actor, const ObjectPtr& merchant, const ObjectPtr& item,
        std::uint32_t revision, int price, std::string_view action, std::string_view subject)
    {
        const auto customer = mWorld.find("inventory:" + actor->mState.mId);
        const auto vendor = mWorld.find("inventory:" + merchant->mState.mId);
        if (!mWorld.authority() || mWorld.mEvaluating || !customer || !vendor || customer == vendor
            || !customer->mState.mResolved || !vendor->mState.mResolved || price < 0)
            return false;

        Transaction transaction;
        const Destination* destination = nullptr;
        if (action == "Travel" || action == "Spells")
        {
            const auto it = catalog().mActors.find(merchant->mState.mRecord);
            if (it == catalog().mActors.end() || customer->mState.mRevision != revision)
                return false;
            const auto& services = it->second;
            if (action == "Travel")
            {
                // Several routes may arrive at different positions in the same cell.
                std::size_t route = 0;
                const auto end = subject.data() + subject.size();
                const auto result = std::from_chars(subject.data(), end, route);
                if (result.ec != std::errc{} || result.ptr != end || route >= services.mTravel.size() || !mWorld.mTravel)
                    return false;
                destination = &services.mTravel[route];
            }
            else
            {
                const std::string spell(subject);
                if (!services.mSpells.contains(spell) || !catalog().mSpells.contains(spell)
                    || knowsSpell(customer, spell))
                    return false;
                auto data = customer->mPrivate;
                data["Spell:" + spell] = true;
                transaction.mWrites.emplace_back(customer->mState, std::move(data));
            }
        }
        else if (action == "Train")
        {
            const auto player = catalog().mActors.find("record:player");
            if (player == catalog().mActors.end() || !player->second.mSkills.contains(std::string(subject))
                || customer->mState.mRevision != revision)
                return false;
            auto data = customer->mPrivate;
            const auto key = "Skill:" + std::string(subject);
            const double bonus = data.contains(key) ? std::get<double>(data.at(key)) : 0;
            data[key] = bonus + 1;
            transaction.mWrites.emplace_back(customer->mState, std::move(data));
        }
        else
        {
            if (action != "Repair" || !item || !item->mValid || !item->mState.mStack
                || item->mState.mRevision != revision || item->mState.mParent != customer->mState.mId
                || !isItemRecord(item->mState.mRecord))
                return false;
            auto state = item->mState;
            auto& stack = *state.mStack;
            const auto maximum = prototype(state.mRecord).mStack->mCondition;
            if (stack.mCondition < 0 || stack.mCondition >= maximum || stack.mCount != 1)
                return false;
            ++state.mRevision;
            stack.mCondition = maximum;
            transaction.mWrites.emplace_back(std::move(state), item->mPrivate);
        }
        if (!stagePayment(transaction, customer, vendor, price))
            return false;
        if (destination && !mWorld.mTravel(actor, *destination))
            return false;
        commit(transaction);
        updateLoad(actor->mState.mId);
        if (action == "Train")
        {
            mWorld.invalidateStats(actor);
            const std::string skill(subject);
            const auto& values = actor->mState.mAttributes;
            const auto& skills = catalog().mActors.at("record:player").mSkills;
            const double base = baseStat(actor, skill, skills.at(skill));
            const double trained = base + std::get<double>(customer->mPrivate.at("Skill:" + skill));
            mWorld.setAttribute(actor, skill, values.contains(skill) ? std::get<double>(values.at(skill)) + 1 : trained, true);
        }
        return true;
    }

    namespace
    {
        int prepare(lua_State* lua)
        {
            auto& bindings = view(lua);
            const auto trader = checkObject(lua, 1, bindings);
            auto* system = bindings.world().mInventorySystem;
            if (!system)
                return 0;
            system->prepareMerchant(trader);
            const auto bag = bindings.world().find("inventory:" + trader->mState.mId);
            if (!bag)
                return 0;
            lua_pushnumber(lua, std::get<double>(bag->mPrivate.at("GoldPool")));
            return 1;
        }

        int settle(lua_State* lua)
        {
            auto& bindings = view(lua);
            auto& world = bindings.world();
            const auto actor = checkObject(lua, 1, bindings);
            const auto trader = checkObject(lua, 2, bindings);
            const auto customer = world.find("inventory:" + actor->mState.mId);
            const auto vendor = world.find("inventory:" + trader->mState.mId);
            luaL_checktype(lua, 3, LUA_TTABLE);
            const double price = checkNumber(lua, 4);
            std::vector<InventorySystem::Transfer> transfers;
            lua_pushnil(lua);
            while (lua_next(lua, 3))
            {
                const auto item = checkObject(lua, -2, bindings);
                const double count = checkNumber(lua, -1);
                if (!(std::abs(count) >= 1 && std::abs(count) <= INT32_MAX && std::floor(count) == count)
                    || item->mState.mRecord == gold)
                    throw std::invalid_argument("Invalid settlement entry");
                transfers.push_back({ item, count > 0 ? customer : vendor, static_cast<unsigned>(std::abs(count)) });
                lua_pop(lua, 1);
            }
            lua_pushboolean(lua, customer && vendor && price >= -INT32_MAX && price <= INT32_MAX
                && std::floor(price) == price && world.mInventorySystem
                && world.mInventorySystem->transfer(actor, transfers, vendor, static_cast<int>(price)));
            return 1;
        }

        int exchange(lua_State* lua)
        {
            auto& bindings = view(lua);
            auto& system = *bindings.world().mInventorySystem;
            const auto actor = checkObject(lua, 1, bindings);
            const auto trader = checkObject(lua, 2, bindings);
            const auto item = lua_isnil(lua, 3) ? nullptr : checkObject(lua, 3, bindings);
            const auto revision = checkNumber(lua, 4);
            const auto price = checkNumber(lua, 5);
            const auto action = checkString(lua, 6);
            const auto subject = lua_isnoneornil(lua, 7) ? std::string_view{} : checkString(lua, 7);
            lua_pushboolean(lua,
                price >= 0 && price <= INT32_MAX && revision >= 0 && revision <= UINT32_MAX
                    && system.exchange(actor, trader, item, static_cast<std::uint32_t>(revision),
                        static_cast<int>(price), action, subject));
            return 1;
        }

        double statValue(World& world, const ObjectPtr& actor, std::string_view name)
        {
            const auto& actors = world.mInventorySystem->catalog().mActors;
            const auto id = actor->mState.mRecord.empty() ? "record:player" : actor->mState.mRecord;
            const std::string key(name);
            if (!actors.contains(id))
                return 0;
            const auto& data = actors.at(id);
            if (data.mAttributes.contains(key))
                return baseStat(actor, key, data.mAttributes.at(key));
            const auto bag = world.find("inventory:" + actor->mState.mId);
            const auto bonus = "Skill:" + key;
            double value = data.mSkills.contains(key) ? baseStat(actor, key, data.mSkills.at(key)) : 0;
            if (bag && bag->mPrivate.contains(bonus))
                value += std::get<double>(bag->mPrivate.at(bonus));
            return value;
        }

        int stat(lua_State* lua)
        {
            auto& bindings = view(lua);
            lua_pushnumber(lua, statValue(bindings.world(), checkObject(lua, 1, bindings), checkString(lua, 2)));
            return 1;
        }

        int training(lua_State* lua)
        {
            auto& bindings = view(lua);
            const auto& catalog = bindings.world().mInventorySystem->catalog();
            lua_newtable(lua);
            int index = 0;
            for (const auto& skill : catalog.mSkillOrder)
            {
                pushString(lua, skill);
                lua_rawseti(lua, -2, ++index);
            }
            lua_pushboolean(lua, catalog.mTrainBaseSkills);
            return 2;
        }

        int services(lua_State* lua)
        {
            auto& bindings = view(lua);
            auto& world = bindings.world();
            const auto actor = checkObject(lua, 1, bindings);
            const auto trader = checkObject(lua, 2, bindings);
            const auto action = checkString(lua, 3);
            const auto& catalog = world.mInventorySystem->catalog();
            const auto bag = world.find("inventory:" + actor->mState.mId);
            const auto merchant = catalog.mActors.find(trader->mState.mRecord);
            lua_newtable(lua);
            if (!bag || (action != "Known" && merchant == catalog.mActors.end()))
                return 1;

            int index = 0;
            const auto offer = [&](const std::string& key, const std::string& name, int cost) {
                lua_newtable(lua);
                pushString(lua, key);
                lua_setfield(lua, -2, "Id");
                pushString(lua, name);
                lua_setfield(lua, -2, "Name");
                lua_pushnumber(lua, cost);
                lua_setfield(lua, -2, "Cost");
                lua_rawseti(lua, -2, ++index);
            };
            if (action == "Travel")
            {
                const auto& routes = merchant->second.mTravel;
                for (std::size_t i = 0; i < routes.size(); ++i)
                {
                    const auto& destination = routes[i];
                    if (!world.mTravel || !world.mHasCell || !world.mHasCell(destination.mCell))
                        continue;
                    lua_newtable(lua);
                    pushString(lua, std::to_string(i));
                    lua_setfield(lua, -2, "Id");
                    pushString(lua, destination.mCell);
                    lua_setfield(lua, -2, "CellId");
                    Math::push(lua, Math::vector3(destination.mPosition));
                    lua_setfield(lua, -2, "Position");
                    lua_rawseti(lua, -2, ++index);
                }
            }
            else if (action == "Known")
            {
                for (const auto& [spell, info] : catalog.mSpells)
                    if (world.mInventorySystem->knowsSpell(bag, spell))
                        offer(spell, info.mName, info.mCost);
            }
            else if (action == "Spells")
            {
                for (const auto& spell : merchant->second.mSpells)
                {
                    const auto found = catalog.mSpells.find(spell);
                    if (found != catalog.mSpells.end() && !world.mInventorySystem->knowsSpell(bag, spell))
                        offer(spell, found->second.mName, found->second.mCost);
                }
            }
            return 1;
        }

        int setting(lua_State* lua)
        {
            const auto& settings = view(lua).world().mGameSettings;
            const auto it = settings.find(checkString(lua, 1));
            if (it == settings.end())
                return 0;
            if (const auto* text = std::get_if<std::string>(&it->second))
                pushString(lua, *text);
            else if (const auto* number = std::get_if<double>(&it->second))
                lua_pushnumber(lua, *number);
            else
                return 0;
            return 1;
        }
    }
}
