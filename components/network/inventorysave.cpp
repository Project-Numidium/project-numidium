#include "inventorysave.hpp"

#include <components/luav2/inventory.hpp>
#include <components/luav2/recordcatalog.hpp>
#include <components/esmloader/worldcontent.hpp>
#include <components/misc/strings/algorithm.hpp>

#include <algorithm>
#include <iterator>
#include <stdexcept>

namespace Network
{
    namespace
    {
        using Persistence::Scope;
        using Persistence::Value;
        using Map = Value::Map;
        using Array = Value::Array;
        using LuaV2::Kind;
        using LuaV2::ObjectState;

        const Persistence::Schema schema{ { Persistence::Domain::Game, "inventory" }, 1 };
        const Persistence::Key recordsKey{ Scope::World, {}, "records" };
        const Persistence::Key worldKey{ Scope::World, {}, "contents" };

        // Keep individual rows below the persistence size limit even for fully attributed stacks.
        constexpr std::size_t pageSize = 32;

        void saveStacks(Persistence::Store& store, const Persistence::Key& key, Array& items,
            const Persistence::Schema& target = schema)
        {
            const auto previous = store.read(target, key);
            const auto oldPages = previous ? std::get<std::int64_t>(previous->mData) : 0;
            auto page = key;
            std::int64_t pages = 0;
            for (std::size_t offset = 0; offset < items.size(); offset += pageSize)
            {
                auto first = items.begin() + offset;
                auto last = items.begin() + std::min(items.size(), offset + pageSize);
                page.mName = key.mName + "." + std::to_string(pages++);
                Array data(std::make_move_iterator(first), std::make_move_iterator(last));
                store.write(target, page, Value{ std::move(data) });
            }
            store.write(target, key, Value{ pages });
            for (auto i = pages; i < oldPages; ++i)
            {
                page.mName = key.mName + "." + std::to_string(i);
                store.erase(target, page);
            }
        }

        Value attributes(const LuaV2::Attributes& source, std::span<const std::string> transient = {})
        {
            Map result;
            for (const auto& [key, value] : source)
                if (std::ranges::find(transient, key) == transient.end())
                    std::visit([&](const auto& v) { result[key] = Value{ v }; }, value);
            return Value{ std::move(result) };
        }

        LuaV2::Attributes readAttributes(const Value& source)
        {
            LuaV2::Attributes result;
            for (const auto& [key, entry] : std::get<Map>(source.mData))
            {
                if (const auto* text = std::get_if<std::string>(&entry.mData))
                    result.emplace(key, *text);
                else if (const auto* number = std::get_if<double>(&entry.mData))
                    result.emplace(key, *number);
                else
                    result.emplace(key, std::get<bool>(entry.mData));
            }
            return result;
        }

        Value mechanics(const LuaV2::Node& actor)
        {
            Map groups;
            for (const auto& [key, values] : actor.mMechanics)
                groups.emplace(key, attributes(values));
            return Value{ std::move(groups) };
        }

        void readMechanics(LuaV2::Node& actor, const Value& data)
        {
            for (const auto& [key, values] : std::get<Map>(data.mData))
                actor.mMechanics[key] = readAttributes(values);
        }

        Value serviceData(const LuaV2::Attributes& source)
        {
            LuaV2::Attributes data;
            for (const auto& [key, value] : source)
                if (key == "GoldPool" || key == "LoadoutInitialized" || key.starts_with("Spell:") || key.starts_with("Skill:")
                    || key.starts_with("Disposition:"))
                    data.emplace(key, value);
            return attributes(data);
        }

        Value point(LuaV2::Point p)
        {
            return Value{ Array{ Value{ double(p.mX) }, Value{ double(p.mY) }, Value{ double(p.mZ) } } };
        }

        LuaV2::Point readPoint(const Value& value)
        {
            const auto& data = std::get<Array>(value.mData);
            return { float(std::get<double>(data.at(0).mData)), float(std::get<double>(data.at(1).mData)),
                float(std::get<double>(data.at(2).mData)) };
        }

        Value saveStack(const LuaV2::Node& node, bool characterItem)
        {
            const auto& state = node.mState;
            const auto& stack = *state.mStack;
            Map data;
            data["id"] = Value{ state.mId };
            data["record"] = Value{ state.mRecord };
            data["revision"] = Value{ std::int64_t(state.mRevision) };
            if (!characterItem)
            {
                data["parent"] = Value{ state.mParent };
                data["position"] = point(state.mPosition);
                data["rotation"] = point(state.mRotation);
                data["reference"] = Value{ std::int64_t(state.mNetworkId) };
            }
            data["count"] = Value{ std::int64_t(stack.mCount) };
            data["condition"] = Value{ std::int64_t(stack.mLegacy.mCondition) };
            data["charge"] = Value{ double(stack.mLegacy.mCharge) };
            data["owner"] = Value{ stack.mLegacy.mOwner };
            data["faction"] = Value{ stack.mLegacy.mFaction };
            data["soul"] = Value{ stack.mLegacy.mSoul };
            data["slot"] = Value{ stack.mSlot };
            data["attributes"] = attributes(state.mAttributes);
            data["private"] = attributes(node.mPrivate);
            return Value{ std::move(data) };
        }

        std::string resolveCell(const WorldSession& world, const std::string& key)
        {
            if (const auto cell = world.graph()->find(key); cell && cell->mState.mKind == Kind::Cell)
                return key;
            for (const auto& [id, node] : world.graph()->objects())
                if (node->mState.mKind == Kind::Cell && Misc::StringUtils::ciEqual(id, key))
                    return id;
            throw std::runtime_error("Missing saved inventory cell " + key);
        }

        void restoreStack(WorldSession& world, const Value& value, ObjectState* gear)
        {
            const auto& data = std::get<Map>(value.mData);
            const auto text = [&](const char* key) { return std::get<std::string>(data.at(key).mData); };
            const auto number = [&](const char* key) {
                auto v = std::get<std::int64_t>(data.at(key).mData);
                if (v < 0 || v > UINT32_MAX)
                    throw std::runtime_error("Invalid saved inventory value");
                return static_cast<std::uint32_t>(v);
            };
            auto state = world.inventory().prototype(text("record"));
            state.mId = text("id");
            // A character can be newer than the world it rejoins. A stack transferred
            // since the world checkpoint must not alias a live placement.
            if (const auto existing = world.graph()->find(state.mId);
                gear && existing && existing->mState.mStack && existing->mState.mRecord == state.mRecord
                && existing->mState.mParent != "inventory:" + gear->mParent)
                state.mId = "stack:" + std::to_string(world.inventory().nextId()++);
            state.mParent = gear ? "inventory:" + gear->mParent : text("parent");
            if (state.mParent.starts_with("cell:") && !world.graph()->find(state.mParent))
                state.mParent = resolveCell(world, state.mParent);
            state.mRevision = number("revision");
            const auto parent = world.graph()->find(state.mParent);
            if (!state.mStack || !parent || world.graph()->find(state.mId) || !number("count")
                || (parent->mState.mKind != Kind::Inventory && parent->mState.mKind != Kind::Cell))
                throw std::runtime_error("Invalid saved item or inventory");
            if (!gear)
            {
                state.mNetworkId = number("reference");
                state.mPosition = readPoint(data.at("position"));
                state.mRotation = readPoint(data.at("rotation"));
            }
            auto& stack = *state.mStack;
            stack.mCount = number("count");
            stack.mLegacy.mCondition = static_cast<int>(std::get<std::int64_t>(data.at("condition").mData));
            stack.mLegacy.mCharge = static_cast<float>(std::get<double>(data.at("charge").mData));
            stack.mLegacy.mOwner = text("owner");
            stack.mLegacy.mFaction = text("faction");
            stack.mLegacy.mSoul = text("soul");
            stack.mSlot = text("slot");
            if (!stack.mSlot.empty())
            {
                // World stacks retain their resident owner. Player stacks use the selected character instead.
                const auto resident = !gear && parent->mState.mKind == Kind::Inventory
                    ? world.graph()->find("equipment:" + parent->mState.mParent) : nullptr;
                if (resident && resident->mState.mKind == Kind::Equipment)
                {
                    gear = &resident->mState;
                    ++gear->mRevision;
                }
                if (!gear || !gear->mSlots.emplace(stack.mSlot, state.mRecord).second)
                    throw std::runtime_error("Invalid equipped item in save");
            }
            state.mAttributes = readAttributes(data.at("attributes"));
            world.inventory().restore(std::move(state), readAttributes(data.at("private")));
        }

        bool restoreStacks(
            Persistence::Store& store, WorldSession& world, const Persistence::Key& key, ObjectState* gear)
        {
            const auto saved = store.read(schema, key);
            if (!saved)
                return false;
            const auto pages = std::get<std::int64_t>(saved->mData);
            auto page = key;
            for (std::int64_t i = 0; i < pages; ++i)
            {
                page.mName = key.mName + "." + std::to_string(i);
                const auto data = store.read(schema, page);
                if (!data)
                    throw std::runtime_error("Missing inventory page");
                for (const auto& stack : std::get<Array>(data->mData))
                    restoreStack(world, stack, gear);
            }
            return true;
        }
    }

    namespace
    {
        const Persistence::Schema simulation{ { Persistence::Domain::Game, "simulation" }, 1 };
        const Persistence::Schema scriptPages{ { Persistence::Domain::Script, "pages" }, 1 };

        void loadPages(Persistence::Store& store, Scope scope, const std::string& subject, Map& target)
        {
            if (!store.version(scriptPages.mNamespace))
                return;
            for (const auto& key : store.keys(scriptPages))
                if (key.mScope == scope && key.mSubject == subject)
                    target[key.mName] = *store.read(scriptPages, key);
        }

        void savePages(Persistence::Store& store, Scope scope, const std::string& subject, const Map& source)
        {
            if (source.empty() && !store.version(scriptPages.mNamespace))
                return;
            store.registerNamespace(scriptPages);
            for (const auto& key : store.keys(scriptPages))
                if (key.mScope == scope && key.mSubject == subject && !source.contains(key.mName))
                    store.erase(scriptPages, key);
            // The destination may be a different snapshot. Compare against that database.
            for (const auto& [name, data] : source)
            {
                const Persistence::Key key{ scope, subject, name };
                if (store.read(scriptPages, key) != data)
                    store.write(scriptPages, key, data);
            }
        }

        const Persistence::Key simulationKey{ Scope::World, {}, "objects" };

        // Some script state belongs to this world's simulation even though its owner is
        // a character. Keep it with the world snapshot when the character is exported.
        Persistence::Key localMechanics(const std::string& subject)
        {
            return { Scope::World, {}, "local." + subject };
        }

        void writeMechanics(Persistence::Store& store, const std::string& subject, const LuaV2::Node& node)
        {
            if (node.mPages)
            {
                savePages(store, Scope::Character, subject, node.mPages->mPortable);
                savePages(store, Scope::CharacterWorld, subject, node.mPages->mLocal);
            }
            Map character, local;
            for (const auto& [key, values] : node.mMechanics)
            {
                const auto it = values.find("WorldScoped");
                auto& group = it != values.end() && it->second == LuaV2::Value(true) ? local : character;
                group.emplace(key, attributes(values));
            }
            store.write(simulation, { Scope::Character, subject, "mechanics" }, Value{ std::move(character) });
            if (local.empty())
                store.erase(simulation, localMechanics(subject));
            else
                store.write(simulation, localMechanics(subject), Value{ std::move(local) });
        }

        const Persistence::Key replicationKey{ Scope::World, {}, "replication" };

        void saveReplication(Persistence::Store& store, const LuaV2::Replication& replication)
        {
            Array entries;
            for (const auto& [id, policy] : replication.mPolicies)
            {
                Map entry;
                entry["id"] = Value{ id };
                entry["scope"] = Value{ static_cast<std::int64_t>(policy.mScope) };
                entry["stats"] = Value{ static_cast<std::int64_t>(policy.mStatScope) };
                entry["owner"] = Value{ policy.mOwner };
                entry["instance"] = Value{ policy.mInstance };
                entry["rule"] = Value{ policy.mRequiresRule };
                Map audience, variants, attributes;
                for (const auto& [key, allowed] : policy.mVisibility)
                    audience[key] = Value{ allowed };
                for (const auto& [key, actor] : policy.mVariants)
                    variants[key] = Value{ actor };
                for (const auto& [key, scope] : policy.mAttributes)
                    attributes[key] = Value{ static_cast<std::int64_t>(scope) };
                entry["audience"] = Value{ std::move(audience) };
                entry["variants"] = Value{ std::move(variants) };
                entry["attributes"] = Value{ std::move(attributes) };
                entries.push_back(Value{ std::move(entry) });
            }
            saveStacks(store, replicationKey, entries, simulation);
        }

        LuaV2::ReplicationScope readScope(const Value& value)
        {
            const auto number = std::get<std::int64_t>(value.mData);
            if (number < 0 || number > static_cast<int>(LuaV2::ReplicationScope::Custom))
                throw std::runtime_error("Unknown saved replication scope");
            return static_cast<LuaV2::ReplicationScope>(number);
        }

        void restoreReplication(Persistence::Store& store, LuaV2::Replication& replication)
        {
            const auto count = store.read(simulation, replicationKey);
            if (!count)
                return;
            auto page = replicationKey;
            for (std::int64_t i = 0; i < std::get<std::int64_t>(count->mData); ++i)
            {
                page.mName = replicationKey.mName + "." + std::to_string(i);
                const auto data = store.read(simulation, page);
                if (!data)
                    throw std::runtime_error("Missing replication policy page");
                for (const auto& value : std::get<Array>(data->mData))
                {
                    const auto& row = std::get<Map>(value.mData);
                    auto& policy = replication.mPolicies[std::get<std::string>(row.at("id").mData)];
                    policy.mScope = readScope(row.at("scope"));
                    if (const auto it = row.find("stats"); it != row.end())
                        policy.mStatScope = readScope(it->second);
                    policy.mOwner = std::get<std::string>(row.at("owner").mData);
                    policy.mInstance = std::get<std::string>(row.at("instance").mData);
                    policy.mRequiresRule = std::get<bool>(row.at("rule").mData);
                    for (const auto& [key, field] : std::get<Map>(row.at("audience").mData))
                        policy.mVisibility[key] = std::get<bool>(field.mData);
                    for (const auto& [key, field] : std::get<Map>(row.at("variants").mData))
                        policy.mVariants[key] = std::get<std::string>(field.mData);
                    for (const auto& [key, field] : std::get<Map>(row.at("attributes").mData))
                        policy.mAttributes[key] = readScope(field);
                }
            }
        }

        void restoreSimulation(Persistence::Store& store, WorldSession& world)
        {
            store.registerNamespace(simulation);
            loadPages(store, Scope::World, {}, world.graph()->mWorldPages);
            restoreReplication(store, world.graph()->mReplication);
            const auto count = store.read(simulation, simulationKey);
            if (!count)
                return;
            auto page = simulationKey;
            for (std::int64_t i = 0; i < std::get<std::int64_t>(count->mData); ++i)
            {
                page.mName = simulationKey.mName + "." + std::to_string(i);
                const auto data = store.read(simulation, page);
                if (!data)
                    throw std::runtime_error("Missing world simulation page");
                for (const auto& value : std::get<Array>(data->mData))
                {
                    const auto& saved = std::get<Map>(value.mData);
                    const auto& id = std::get<std::string>(saved.at("id").mData);
                    const auto& record = std::get<std::string>(saved.at("record").mData);
                    auto node = world.graph()->find(id);
                    if (!node && saved.contains("scenery"))
                        node = world.resolveScenery(std::get<std::string>(saved.at("cell").mData), std::stoul(id));
                    if (!node)
                    {
                        const auto number = std::stoul(id);
                        if (number < 0xff000000u || std::to_string(number) != id)
                            throw std::runtime_error("Missing saved world object " + id);
                        auto state = world.inventory().prototype(record);
                        state.mId = id;
                        state.mNetworkId = static_cast<std::uint32_t>(number);
                        node = world.inventory().place(std::move(state));
                    }
                    if (node->mState.mRecord != record)
                        throw std::runtime_error("Saved actor record changed");
                    if (const auto parts = saved.find("rigid"); parts != saved.end())
                    {
                        for (const auto& item : std::get<Array>(parts->second.mData))
                        {
                            const auto& fields = std::get<Array>(item.mData);
                            auto& part = node->mState.mRigidBodies.emplace_back();
                            part.mNode = static_cast<std::uint32_t>(std::get<std::int64_t>(fields.at(0).mData));
                            part.mPose.mPosition = readPoint(fields.at(1));
                            part.mLinear = readPoint(fields.at(2));
                            part.mAngular = readPoint(fields.at(3));
                            part.mAwake = std::get<bool>(fields.at(4).mData);
                            for (unsigned j = 0; j < 4; ++j)
                                part.mPose.mRotation[j] = static_cast<float>(std::get<double>(fields.at(5 + j).mData));
                        }
                    }
                    auto& state = node->mState;
                    if (state.mKind == Kind::NPC || state.mKind == Kind::Creature)
                    {
                        if (!saved.contains("pendingPlacement"))
                            world.graph()->mPendingPlacements.erase(id);
                        state.mGrounded = saved.contains("grounded");
                        if (const auto inertia = saved.find("inertia"); inertia != saved.end())
                            state.mInertia = readPoint(inertia->second);
                    }
                    if (state.mKind == Kind::Door || (state.mKind == Kind::Activator && saved.contains("opened")))
                    {
                        if (saved.contains("opened") && state.mNetworkId != world.door().mId)
                        {
                            state.mOpen = std::get<bool>(saved.at("opened").mData);
                            state.mRevision = static_cast<std::uint32_t>(std::get<std::int64_t>(saved.at("revision").mData));
                        }
                        for (auto& [key, field] : readAttributes(saved.at("public")))
                            state.mAttributes.insert_or_assign(key, std::move(field));
                    }
                    else
                    {
                        auto fields = readAttributes(saved.at("public"));
                        // Skeleton bounds belong to the loaded content, including when
                        // restoring a cell saved before the bounds were replicated.
                        if (state.mKind == Kind::Cell)
                            for (const auto* key : { "HumanoidHeight", "BeastHeight" })
                                if (const auto it = state.mAttributes.find(key); it != state.mAttributes.end())
                                    fields[key] = it->second;
                        state.mAttributes = std::move(fields);
                    }
                    if (world.graph()->mActorBounds && isA(state.mKind, "Actor"))
                        state.mBounds = world.graph()->mActorBounds(state, world.graph()->mRecords.get());
                    if (state.mAttributes.contains("Disabled"))
                        world.graph()->mDisabledChanged(state);
                    node->mPrivate = readAttributes(saved.at("private"));
                    if (const auto& content = world.worldContent())
                        for (const auto& key : content->mTransientAttributes)
                        {
                            node->mPrivate.erase(key);
                            state.mAttributes.erase(key);
                        }
                    if (const auto fields = saved.find("mechanics"); fields != saved.end())
                        readMechanics(*node, fields->second);
                    if (state.mKind != Kind::Cell && id != "simulation")
                    {
                        state.mParent = resolveCell(world, std::get<std::string>(saved.at("cell").mData));
                        state.mPosition = readPoint(saved.at("position"));
                        state.mRotation = readPoint(saved.at("rotation"));
                    }
                }
            }
        }
    }

    void writeSimulation(Persistence::Store store, const WorldSession& world)
    {
        Array objects;
        world.forEachSavedObject([&](const auto& id, const auto& node) {
            const auto& state = node->mState;
            const bool scenery = state.mKind == Kind::Static || state.mKind == Kind::Activator
                || state.mKind == Kind::WorldObject
                || (state.mStack && state.mNetworkId && state.mParent.starts_with("cell:"));
            if (id != "simulation" && !state.mAttributes.contains("SpawnList") && state.mKind != Kind::Cell
                && state.mKind != Kind::NPC && state.mKind != Kind::Creature && state.mKind != Kind::Container
                && state.mKind != Kind::Door
                && !(scenery && (state.mOpen || state.mAttributes.contains("Disabled")
                    || state.mAttributes.contains("AnimationSequence") || state.mAttributes.contains("Destroyed")
                    || !state.mRigidBodies.empty())))
                return;
            Map entry;
            if (scenery)
                entry["scenery"] = Value{ true };
            entry["id"] = Value{ id };
            entry["record"] = Value{ state.mRecord };
            entry["cell"] = Value{ state.mParent };
            entry["position"] = point(state.mPosition);
            entry["rotation"] = point(state.mRotation);
            if (!state.mRigidBodies.empty())
            {
                Array parts;
                for (const auto& part : state.mRigidBodies)
                {
                    Array fields{ Value{ std::int64_t(part.mNode) }, point(part.mPose.mPosition), point(part.mLinear),
                        point(part.mAngular), Value{ part.mAwake } };
                    for (float v : part.mPose.mRotation)
                        fields.emplace_back(Value{ double(v) });
                    parts.emplace_back(Value{ std::move(fields) });
                }
                entry["rigid"] = Value{ std::move(parts) };
            }
            if (state.mKind == Kind::NPC || state.mKind == Kind::Creature)
            {
                if (world.graph()->mPendingPlacements.contains(id))
                    entry["pendingPlacement"] = Value{ true };
                if (state.mGrounded)
                    entry["grounded"] = Value{ true };
                if (state.mInertia != Physics::Point{})
                    entry["inertia"] = point(state.mInertia);
            }
            std::span<const std::string> transient;
            if (const auto& content = world.worldContent())
                transient = content->mTransientAttributes;
            entry["private"] = attributes(node->mPrivate, transient);
            if (state.mKind == Kind::Cell)
            {
                auto fields = state.mAttributes;
                fields.erase("HumanoidHeight");
                fields.erase("BeastHeight");
                entry["public"] = attributes(fields, transient);
            }
            else
                entry["public"] = attributes(state.mAttributes, transient);
            if ((state.mKind == Kind::Door || (state.mKind == Kind::Activator && state.mOpen))
                && state.mNetworkId != world.door().mId)
            {
                entry["opened"] = Value{ state.mOpen };
                entry["revision"] = Value{ std::int64_t(state.mRevision) };
            }
            if (!node->mMechanics.empty())
                entry["mechanics"] = mechanics(*node);
            objects.push_back(Value{ std::move(entry) });
        });
        saveStacks(store, simulationKey, objects, simulation);
        Map overrides;
        for (const auto& [id, enabled] : world.placementOverrides())
            overrides[std::to_string(id)] = Value{ enabled };
        store.write(simulation, { Scope::World, {}, "placementEnabled" }, Value{ std::move(overrides) });
        Map lives;
        for (const auto& [id, life] : world.graph()->mPendingActorLife)
        {
            Map fields{ { "dead", Value{ life.mDead } }, { "health", Value{ *life.mHealth } } };
            if (life.mRecoverAt)
                fields["recoverAt"] = Value{ *life.mRecoverAt };
            lives[std::to_string(id)] = Value{ std::move(fields) };
        }
        store.write(simulation, { Scope::World, {}, "pendingActorLife" }, Value{ std::move(lives) });
        savePages(store, Scope::World, {}, world.graph()->mWorldPages);
        saveReplication(store, world.graph()->mReplication);
        for (const auto& [id, player] : world.players())
        {
            const auto node = world.graph()->find("actor:" + std::to_string(id));
            if (node)
                writeMechanics(store, player.mCharacter.toString(), *node);
        }
    }

    namespace
    {
        // Collect on world load, before any scripts can hold references. Saved stacks include unloaded cells
        // and offline characters. A runtime definition created explicitly by a mod is always retained.
        std::set<std::string> savedRecordRoots(Persistence::Store& store)
        {
            std::set<std::string> roots;
            for (const auto& key : store.keys(schema))
            {
                if (key.mName.starts_with("items."))
                {
                    const auto page = store.read(schema, key);
                    for (const auto& row : std::get<Array>(page->mData))
                        roots.insert(std::get<std::string>(std::get<Map>(row.mData).at("record").mData));
                }
                else if (key.mName == "services")
                {
                    const auto services = store.read(schema, key);
                    for (const auto& [field, value] : std::get<Map>(services->mData))
                        if (field.starts_with("Spell:"))
                            roots.insert("record:" + field.substr(6));
                }
            }
            return roots;
        }

        void readRecords(Persistence::Store& store, WorldSession& world, const Persistence::Key& origin,
            std::map<std::string, Map>& rows, std::set<std::string>& roots)
        {
            const auto count = store.read(schema, origin);
            if (!count)
                return;
            const auto pages = std::get<std::int64_t>(count->mData);
            if (pages < 0 || pages > 4096 / pageSize || !world.graph()->mRecords)
                throw std::runtime_error("Invalid runtime record catalog");
            for (std::int64_t i = 0; i < pages; ++i)
            {
                auto page = origin;
                page.mName += "." + std::to_string(i);
                const auto entries = store.read(schema, page);
                if (!entries)
                    throw std::runtime_error("Missing runtime records");
                for (const auto& entry : std::get<Array>(entries->mData))
                {
                    const auto& row = std::get<Map>(entry.mData);
                    const auto key = "record:" + std::get<std::string>(row.at("id").mData);
                    if (!rows.emplace(key, row).second && origin.mScope == Scope::World)
                        throw std::runtime_error("Duplicate runtime record");
                    if (!row.contains("generated") || !std::get<bool>(row.at("generated").mData))
                        roots.insert(key);
                }
            }
        }

        void restoreRecords(Persistence::Store& store, WorldSession& world, bool reconcile)
        {
            std::map<std::string, Map> rows;
            std::set<std::string> roots;
            readRecords(store, world, recordsKey, rows, roots);
            auto& inventory = world.inventory();
            for (const auto& key : store.keys(schema))
            {
                if (key.mScope != Scope::Character || key.mName != "counters")
                    continue;
                // A departing character can own new stacks and definitions ahead of the world clock.
                const auto saved = store.read(schema, key).value();
                const auto& counters = std::get<Array>(saved.mData);
                inventory.nextId() = std::max<std::uint64_t>(
                    inventory.nextId(), std::get<std::int64_t>(counters.at(0).mData));
                inventory.nextRecordId() = std::max<std::uint64_t>(
                    inventory.nextRecordId(), std::get<std::int64_t>(counters.at(1).mData));
                readRecords(store, world, { Scope::Character, key.mSubject, "records" }, rows, roots);
            }
            if (rows.empty())
                return;
            roots.merge(savedRecordRoots(store));
            // Item definitions refer to enchantments. Magic effects and item templates are content records.
            for (const auto& [key, row] : rows)
            {
                if (!roots.contains(key))
                    continue;
                const auto& fields = std::get<Map>(row.at("fields").mData);
                if (fields.contains("EnchantmentId"))
                    roots.insert("record:" + std::get<std::string>(fields.at("EnchantmentId").mData));
            }

            for (const bool dependencies : { true, false })
                for (const auto& [key, row] : rows)
                {
                    if (!roots.contains(key))
                        continue;
                    LuaV2::RecordDraft draft;
                    draft.mSource = std::get<std::string>(row.at("source").mData);
                    draft.mId = key.substr(7);
                    if (row.contains("collection"))
                        draft.mCollection = std::get<std::string>(row.at("collection").mData);
                    else if (const auto* source = world.graph()->mRecords->find(draft.mSource))
                        draft.mCollection = source->mType->mCollection;
                    if ((draft.mCollection == "Enchantments") != dependencies)
                        continue;
                    if (reconcile && !draft.mSource.empty()
                        && !world.graph()->mRecords->find(draft.mSource, draft.mCollection))
                        continue;
                    const auto revision = std::get<std::int64_t>(row.at("revision").mData);
                    if (revision < 1 || revision > UINT32_MAX)
                        throw std::runtime_error("Invalid runtime record revision");
                    draft.mFields = readAttributes(row.at("fields"));
                    if (row.contains("effects"))
                        for (const auto& effect : std::get<Array>(row.at("effects").mData))
                            draft.mEffects.push_back(readAttributes(effect));
                    if (reconcile)
                    {
                        const auto& records = *world.graph()->mRecords;
                        const auto missing = [&](const LuaV2::Attributes& fields, const char* field, const char* group) {
                            const auto it = fields.find(field);
                            if (it == fields.end())
                                return false;
                            const auto& id = std::get<std::string>(it->second);
                            return !id.empty() && !records.find(id, group)
                                && !world.graph()->mDynamicRecords.contains("record:" + id);
                        };
                        if (missing(draft.mFields, "EnchantmentId", "Enchantments")
                            || std::ranges::any_of(draft.mEffects, [&](const auto& effect) {
                                return missing(effect, "EffectId", "MagicEffects") || missing(effect, "SkillId", "Skills");
                            }))
                            continue;
                    }
                    const bool generated = row.contains("generated") && std::get<bool>(row.at("generated").mData);
                    const bool editable = !row.contains("editable") || std::get<bool>(row.at("editable").mData);
                    inventory.publishRecord(inventory.restoreRecord(
                        std::move(draft), generated, editable, static_cast<std::uint32_t>(revision)));
                }
        }
    }

    void restoreInventories(Persistence::Store store, WorldSession& world, ContentMapping* mapping)
    {
        store.registerNamespace(schema);
        restoreRecords(store, world, mapping != nullptr);
        auto value = store.read(schema, worldKey);
        // Resolve placed references before applying snapshots, even for an unoccupied cell.
        if (value)
        {
            const auto& data = std::get<Map>(value->mData);
            if (const auto cells = data.find("cells"); cells != data.end())
                for (const auto& name : std::get<Array>(cells->second.mData))
                    world.loadCellObjects(std::get<std::string>(name.mData));
        }
        if (mapping)
            reconcileSimulation(store, world, *mapping);
        restoreSimulation(store, world);
        if (const auto changes = store.read(simulation, { Scope::World, {}, "placementEnabled" }))
            for (const auto& [key, setting] : std::get<Map>(changes->mData))
            {
                const auto id = static_cast<std::uint32_t>(std::stoul(key));
                const auto current = mapping ? mapping->reference(id) : std::optional(id);
                if (current)
                    world.setPlacementEnabled(*current, std::get<bool>(setting.mData));
            }
        if (const auto lives = store.read(simulation, { Scope::World, {}, "pendingActorLife" }))
            for (const auto& [key, entry] : std::get<Map>(lives->mData))
            {
                const auto id = static_cast<std::uint32_t>(std::stoul(key));
                const auto current = mapping ? mapping->reference(id) : std::optional(id);
                if (!current)
                    continue;
                const auto& fields = std::get<Map>(entry.mData);
                LuaV2::ActorLife life{ std::get<bool>(fields.at("dead").mData),
                    std::get<double>(fields.at("health").mData) };
                if (const auto it = fields.find("recoverAt"); it != fields.end())
                    life.mRecoverAt = std::get<double>(it->second.mData);
                if (!world.graph()->setActorLife(*current, life) && !mapping)
                    throw std::runtime_error("Invalid saved actor life state for " + key);
            }
        std::map<std::uint32_t, std::string> previous;
        const Persistence::Key baseline{ Scope::World, {}, "placements" };
        const bool hasBaseline = mapping && store.read(schema, baseline).has_value();
        if (mapping)
        {
            reconcileInventory(store, world, *mapping);
            // The number of placements can stay the same when indices move.
            store.erase(schema, { Scope::World, {}, "placementCount" });
            value = store.read(schema, worldKey);
            if (hasBaseline)
                for (const auto& key : store.keys(schema))
                    if (key.mName.starts_with("placements."))
                    {
                        const auto page = store.read(schema, key);
                        for (const auto& entry : std::get<Array>(page->mData))
                        {
                            const auto& row = std::get<Array>(entry.mData);
                            if (auto ref = mapping->reference(static_cast<std::uint32_t>(
                                    std::get<std::int64_t>(row.at(0).mData))))
                                previous.emplace(*ref, std::get<std::string>(row.at(1).mData));
                        }
                    }
        }
        if (!value)
            return;
        const auto& data = std::get<Map>(value->mData);
        auto& inventorySystem = world.inventory();
        if (data.contains("nextRecord"))
            inventorySystem.nextRecordId() = std::max<std::uint64_t>(
                inventorySystem.nextRecordId(), std::get<std::int64_t>(data.at("nextRecord").mData));
        inventorySystem.nextId() = std::max<std::uint64_t>(inventorySystem.nextId(), std::get<std::int64_t>(data.at("next").mData));
        auto& graph = *world.graph();
        // Only replace placements that were part of the saved simulation. Newly added cells
        // must retain their original loose items, even if another cell was already looted.
        std::set<std::string> savedCells;
        if (const auto cells = data.find("cells"); cells != data.end())
        {
            for (const auto& name : std::get<Array>(cells->second.mData))
                savedCells.insert(resolveCell(world, std::get<std::string>(name.mData)));
        }
        else if (world.worldContent())
            savedCells.insert("cell:" + world.worldContent()->mCellName);
        // The simulation page has the latest physics pose, even when no inventory changed that tick.
        std::map<std::string, LuaV2::ObjectPtr> simulated;
        for (auto it = graph.objects().begin(); it != graph.objects().end();)
        {
            const auto item = (it++)->second;
            const auto& state = item->mState;
            if (!state.mStack || !savedCells.contains(state.mParent))
                continue;
            if (mapping && state.mNetworkId)
            {
                const auto old = previous.find(state.mNetworkId);
                if (hasBaseline ? old == previous.end() || old->second != state.mRecord
                                : mapping->added(state.mNetworkId))
                    continue;
            }
            if (!state.mRigidBodies.empty())
                simulated.emplace(state.mId, item);
            graph.remove(state.mId);
        }
        if (const auto found = data.find("merchants"); found != data.end())
            for (const auto& [id, attributes] : std::get<Map>(found->second.mData))
            {
                const auto bag = graph.find(id);
                if (!bag || bag->mState.mKind != Kind::Inventory)
                    throw std::runtime_error("Missing merchant inventory");
                bag->mPrivate = readAttributes(attributes);
            }
        for (const auto& [id, revision] : std::get<Map>(data.at("resolved").mData))
        {
            const auto inventory = graph.find(id);
            if (!inventory || inventory->mState.mKind != Kind::Inventory)
                throw std::runtime_error("Missing saved inventory");
            auto state = inventory->mState;
            state.mResolved = true;
            state.mRevision = static_cast<std::uint32_t>(std::get<std::int64_t>(revision.mData));
            graph.put(std::move(state));
        }
        if (!restoreStacks(store, world, { Scope::World, {}, "items" }, nullptr))
            throw std::runtime_error("Missing saved world items");
        for (auto& [id, previousItem] : simulated)
        {
            const auto node = graph.find(id);
            if (!node || node->mState.mParent != previousItem->mState.mParent)
                continue;
            node->mState.mPosition = previousItem->mState.mPosition;
            node->mState.mRotation = previousItem->mState.mRotation;
            node->mState.mRigidBodies = std::move(previousItem->mState.mRigidBodies);
        }
    }

    bool restoreCharacterInventory(Persistence::Store store, WorldSession& world, const ActivePlayer& player)
    {
        const auto actor = "actor:" + std::to_string(player.mActor.mId);
        const auto node = world.graph()->find(actor);
        loadPages(store, Scope::Character, player.mCharacter.toString(), node->pages().mPortable);
        loadPages(store, Scope::CharacterWorld, player.mCharacter.toString(), node->pages().mLocal);
        if (auto data = store.read(simulation, { Scope::Character, player.mCharacter.toString(), "mechanics" }))
            readMechanics(*world.graph()->find(actor), *data);
        if (auto data = store.read(simulation, localMechanics(player.mCharacter.toString())))
            readMechanics(*world.graph()->find(actor), *data);
        auto gear = world.graph()->find("equipment:" + actor)->mState;
        if (!restoreStacks(store, world, { Scope::Character, player.mCharacter.toString(), "items" }, &gear))
            return false;
        auto inventory = world.graph()->find("inventory:" + actor)->mState;
        const auto stats = store.read(schema, { Scope::Character, player.mCharacter.toString(), "services" });
        if (stats)
            world.graph()->find(inventory.mId)->mPrivate = readAttributes(*stats);
        // Earlier replica characters saved an empty placeholder inventory.
        const auto bag = world.graph()->find(inventory.mId);
        if (world.graph()->mPendingInventories.contains(actor) && !bag->mPrivate.contains("LoadoutInitialized")
            && gear.mSlots.empty() && std::ranges::none_of(world.graph()->objects(),
                [&](const auto& entry) { return entry.second->mState.mParent == inventory.mId; }))
            return false;
        inventory.mResolved = true;
        world.graph()->put(std::move(inventory));
        world.graph()->put(std::move(gear));
        if (world.graph()->mExecuteInventory)
        {
            world.inventory().applyTraining(world.graph()->find(actor));
            world.inventory().updateLoad(actor);
        }
        return true;
    }

    void saveCharacterStacks(Persistence::Store store, CharacterId character, Persistence::Value::Array& items)
    {
        saveStacks(store, { Scope::Character, character.toString(), "items" }, items);
    }

    static void writeRecords(Persistence::Store& store, const WorldSession& world,
        const Persistence::Key& target, const std::set<std::string>* used = nullptr)
    {
        if (!world.graph()->mDynamicRecords.empty() || store.read(schema, target))
        {
            Array records;
            for (const auto& [key, node] : world.graph()->mDynamicRecords)
            {
                if (used && !used->contains(key))
                    continue;
                const auto& state = node->mState;
                Map row;
                row["id"] = Value{ key.substr(7) };
                row["source"] = Value{ state.mRecord.empty() ? std::string{} : state.mRecord.substr(7) };
                row["collection"] = Value{ state.mRecordData->mCollection };
                row["generated"] = Value{ state.mRecordData->mGenerated };
                row["editable"] = Value{ state.mRecordData->mMutable };
                Array effects;
                for (const auto& effect : state.mRecordData->mEffects)
                    effects.push_back(attributes(effect));
                row["effects"] = Value{ std::move(effects) };
                row["revision"] = Value{ std::int64_t(state.mRevision) };
                row["fields"] = attributes(state.mAttributes);
                records.emplace_back(std::move(row));
            }
            saveStacks(store, target, records);
        }
    }

    void writePlayer(Persistence::Store store, const WorldSession& world, const ActivePlayer& player)
    {
        const auto actor = "actor:" + std::to_string(player.mActor.mId);
        const auto inventory = "inventory:" + actor;
        const auto subject = player.mCharacter.toString();
        Array items;
        std::set<std::string> used;
        for (const auto& [id, node] : world.graph()->objects())
        {
            if (!node->mState.mStack || node->mState.mParent != inventory)
                continue;
            items.push_back(saveStack(*node, true));
            used.insert(node->mState.mRecord);
            const auto& records = world.graph()->mDynamicRecords;
            if (auto it = records.find(node->mState.mRecord); it != records.end())
            {
                const auto& fields = it->second->mState.mAttributes;
                if (const auto enchantment = fields.find("EnchantmentId"); enchantment != fields.end())
                    used.insert("record:" + std::get<std::string>(enchantment->second));
            }
        }
        const auto& services = world.graph()->find(inventory)->mPrivate;
        for (const auto& [field, value] : services)
            if (field.starts_with("Spell:"))
                used.insert("record:" + field.substr(6));

        saveCharacterStacks(store, player.mCharacter, items);
        store.write(schema, { Scope::Character, subject, "services" }, serviceData(services));
        writeMechanics(store, subject, *world.graph()->find(actor));
        writeRecords(store, world, { Scope::Character, subject, "records" }, &used);
        store.write(schema, { Scope::Character, subject, "counters" },
            Value{ Array{ Value{ std::int64_t(world.inventory().nextId()) },
                Value{ std::int64_t(world.inventory().nextRecordId()) } } });
    }

    void writeInventories(Persistence::Store store, const WorldSession& world)
    {
        std::map<std::string, Array> characters;
        for (const auto& [actor, player] : world.players())
            characters.try_emplace("inventory:actor:" + std::to_string(actor));

        Array items;
        Map resolved;
        Map merchants;
        Array cells;
        world.forEachSavedObject([&](const auto& id, const auto& node) {
            const auto& state = node->mState;
            if (state.mKind == Kind::Cell)
                cells.push_back(Value{ id });
            if (state.mKind == Kind::Inventory && state.mResolved && !characters.contains(id))
            {
                resolved[id] = Value{ std::int64_t(state.mRevision) };
                if (node->mPrivate.contains("GoldPool"))
                    merchants[id] = serviceData(node->mPrivate);
            }
            if (!state.mStack)
                return;
            auto it = characters.find(state.mParent);
            const bool characterItem = it != characters.end();
            (characterItem ? it->second : items).push_back(saveStack(*node, characterItem));
        });
        Map data;
        data["nextRecord"] = Value{ std::int64_t(world.inventory().nextRecordId()) };
        data["next"] = Value{ std::int64_t(world.inventory().nextId()) };
        data["cells"] = Value{ std::move(cells) };
        data["merchants"] = Value{ std::move(merchants) };
        data["resolved"] = Value{ std::move(resolved) };

        // Include looted references so a plugin update can add items in previously visited cells.
        const Persistence::Key sizeKey{ Scope::World, {}, "placementCount" };
        const auto size = static_cast<std::int64_t>(world.initialItems().size());
        const auto previousSize = store.read(schema, sizeKey);
        if (!previousSize || std::get<std::int64_t>(previousSize->mData) != size)
        {
            Array placements;
            for (const auto& [id, record] : world.initialItems())
                placements.emplace_back(Value{ Array{ Value{ std::int64_t(id) }, Value{ record } } });
            saveStacks(store, { Scope::World, {}, "placements" }, placements);
            store.write(schema, sizeKey, Value{ size });
        }
        writeRecords(store, world, recordsKey);
        // The checkpoint now includes all generated records and ID reservations, even for offline players.
        for (const auto& key : store.keys(schema))
            if (key.mScope == Scope::Character && (key.mName == "counters" || key.mName == "records"
                    || key.mName.starts_with("records.")))
                store.erase(schema, key);
        store.write(schema, worldKey, Value{ std::move(data) });
        saveStacks(store, { Scope::World, {}, "items" }, items);
        for (const auto& [actor, player] : world.players())
            saveCharacterStacks(store, player.mCharacter,
                characters.at("inventory:actor:" + std::to_string(actor)));
        for (const auto& [actor, player] : world.players())
        {
            const auto bag = world.graph()->find("inventory:actor:" + std::to_string(actor));
            if (bag)
                store.write(
                    schema, { Scope::Character, player.mCharacter.toString(), "services" }, serviceData(bag->mPrivate));
        }
    }
}
