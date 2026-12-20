#include "charactersave.hpp"
#include "inventorysave.hpp"

#include <components/luav2/morrowindrecords.hpp>

#include <algorithm>
#include <cmath>
#include <set>

namespace Network
{
    namespace
    {
        using Persistence::Scope;
        using Persistence::Value;
        using Map = Value::Map;
        using Array = Value::Array;
        const Persistence::Schema inventory{ { Persistence::Domain::Game, "inventory" }, 1 };
        const Persistence::Schema simulation{ { Persistence::Domain::Game, "simulation" }, 1 };

        const std::string& text(const Map& values, const std::string& key)
        {
            return std::get<std::string>(values.at(key).mData);
        }

        Map group(const Map& values, const std::string& key)
        {
            return values.contains(key) ? std::get<Map>(values.at(key).mData) : Map{};
        }

        Map readMap(Persistence::Store store, const Persistence::Schema& schema, CharacterId id, const char* name)
        {
            const auto value = store.read(schema, { Scope::Character, id.toString(), name });
            return value ? std::get<Map>(value->mData) : Map{};
        }

        Array readPages(Persistence::Store store, Persistence::Key key)
        {
            Array result;
            const auto count = store.read(inventory, key);
            if (!count)
                return result;
            const auto name = key.mName;
            for (std::int64_t i = 0; i < std::get<std::int64_t>(count->mData); ++i)
            {
                key.mName = name + "." + std::to_string(i);
                auto page = store.read(inventory, key).value();
                auto& rows = std::get<Array>(page.mData);
                result.insert(result.end(), rows.begin(), rows.end());
            }
            return result;
        }

        // Character fields share groups with per-world data, including bounty and menu locks.
        constexpr const char* characterGroups[] = { "MWClass", "BaseStats", "Progress", "Vitals", "MWProfile", "SkillIncreases", "StartingMagic" };

        bool isCharacterField(std::string_view groupName, std::string_view key)
        {
            if (groupName == "MWProfile")
                return key == "Name" || key == "Race" || key == "Class" || key == "BirthSign" || key == "Head"
                    || key == "Hair" || key == "Female";
            if (groupName == "Vitals")
                return key != "Bounty";
            return true;
        }

        Map portableGroups(const Map& source)
        {
            Map result;
            for (const auto* name : characterGroups)
            {
                auto fields = group(source, name);
                std::erase_if(fields, [name](const auto& pair) { return !isCharacterField(name, pair.first); });
                if (!fields.empty())
                    result[name] = Value{ std::move(fields) };
            }
            return result;
        }

        void replaceCharacterFields(Map& mechanics, const Map& incoming)
        {
            // Clear old progress even when a group or field is absent from the selected character.
            for (const auto* name : characterGroups)
            {
                auto fields = group(mechanics, name);
                std::erase_if(fields, [name](const auto& pair) { return isCharacterField(name, pair.first); });
                const auto selected = group(incoming, name);
                fields.insert(selected.begin(), selected.end());
                if (fields.empty())
                    mechanics.erase(name);
                else
                    mechanics[name] = Value{ std::move(fields) };
            }
        }

        LuaV2::Attributes attributes(const Map& source)
        {
            LuaV2::Attributes fields;
            for (const auto& [key, value] : source)
            {
                if (const auto* s = std::get_if<std::string>(&value.mData))
                    fields.emplace(key, *s);
                else if (const auto* b = std::get_if<bool>(&value.mData))
                    fields.emplace(key, *b);
                else
                    fields.emplace(key, std::get<double>(value.mData));
            }
            return fields;
        }

        void checkMechanics(const Map& mechanics)
        {
            for (const auto& [key, row] : mechanics)
            {
                const auto& fields = std::get<Map>(row.mData);
                for (const auto& [name, field] : fields)
                {
                    if (name.empty() || name.size() > 96)
                        throw std::runtime_error("Invalid character stat");
                    if (key == "MWProfile")
                    {
                        if (name == "Female")
                            static_cast<void>(std::get<bool>(field.mData));
                        else if (text(fields, name).size() > 256)
                            throw std::runtime_error("Invalid profile field");
                    }
                    else if (key == "StartingMagic")
                    {
                        if (name != "Granted" || !std::holds_alternative<bool>(field.mData))
                            throw std::runtime_error("Invalid starting magic flag");
                    }
                    else if (key == "MWClass")
                    {
                        if (const auto* value = std::get_if<std::string>(&field.mData))
                        {
                            if (value->size() > 4096 || name == "Specialization")
                                throw std::runtime_error("Invalid class field");
                        }
                        else if (name == "Specialization")
                            static_cast<void>(std::get<double>(field.mData));
                        else if (!std::holds_alternative<bool>(field.mData)
                            && !std::holds_alternative<double>(field.mData))
                            throw std::runtime_error("Invalid class value");
                    }
                    else if (std::abs(std::get<double>(field.mData)) > 1000000)
                        throw std::runtime_error("Invalid character stat");
                }
            }
        }

        // Validate each definition with the same rules as crafting. Resolve enchantments before their items.
        struct Definitions
        {
            std::map<std::string, LuaV2::ObjectState> mStates;

            std::string resolve(const std::string& key) const
            {
                auto it = mStates.find(key);
                return it == mStates.end() ? key : it->second.mId;
            }

            void prepare(WorldSession& world, const Map& records)
            {
                if (records.size() + world.graph()->mDynamicRecords.size() > 4096)
                    throw std::runtime_error("Too many dynamic records");
                for (bool dependencies : { true, false })
                {
                    for (const auto& [id, record] : records)
                    {
                        const auto& row = std::get<Map>(record.mData);
                        const auto& type = text(row, "collection");
                        if ((type == "Enchantments") != dependencies)
                            continue;
                        if (type != "Enchantments" && type != "Spells"
                            && !LuaV2::MorrowindRecords::collectionType(type).isA("ItemRecord"))
                            throw std::runtime_error("Invalid character record type");
                        LuaV2::RecordDraft draft;
                        draft.mCollection = type;
                        draft.mSource = text(row, "source");
                        draft.mFields = attributes(group(row, "fields"));
                        for (const auto& effect : std::get<Array>(row.at("effects").mData))
                            draft.mEffects.push_back(attributes(std::get<Map>(effect.mData)));
                        const LuaV2::ObjectState* dependency = nullptr;
                        if (auto it = draft.mFields.find("EnchantmentId"); it != draft.mFields.end())
                        {
                            const auto key = "record:" + std::get<std::string>(it->second);
                            if (mStates.contains(key))
                            {
                                dependency = &mStates.at(key);
                                it->second = dependency->mId.substr(7);
                            }
                        }
                        auto state = world.inventory().prepareRecord(std::move(draft), true, dependency);
                        mStates.emplace(id, std::move(state));
                    }
                }
            }
        };
    }

    CharacterSave exportCharacter(Persistence::Store store, const WorldSession& world, const ActivePlayer& player)
    {
        const auto character = player.mCharacter;
        const auto actor = world.graph()->find("actor:" + std::to_string(player.mActor.mId));
        const auto name = actor->mState.mName;
        auto groups = portableGroups(readMap(store, simulation, character, "mechanics"));
        const auto profile = group(groups, "MWProfile");
        auto items = readPages(store, { Scope::Character, character.toString(), "items" });
        auto services = readMap(store, inventory, character, "services");
        std::erase_if(services,
            [](const auto& entry) { return !entry.first.starts_with("Skill:") && !entry.first.starts_with("Spell:"); });

        std::set<std::string> used;
        for (const auto& item : items)
            used.insert(text(std::get<Map>(item.mData), "record"));
        for (const auto& [key, value] : services)
            if (key.starts_with("Spell:"))
                used.insert("record:" + key.substr(6));

        Map definitions;
        const Persistence::Key extra{ Scope::Character, character.toString(), "records" };
        const auto records = store.read(inventory, extra)
            ? readPages(store, extra)
            : readPages(store, { Scope::World, {}, "records" });
        for (const auto& entry : records)
        {
            const auto& row = std::get<Map>(entry.mData);
            const auto fields = group(row, "fields");
            if (used.contains("record:" + text(row, "id")) && fields.contains("EnchantmentId"))
                used.insert("record:" + text(fields, "EnchantmentId"));
        }
        for (const auto& entry : records)
        {
            const auto id = "record:" + text(std::get<Map>(entry.mData), "id");
            if (used.contains(id))
                definitions.emplace(id, entry);
        }
        const auto vitals = group(groups, "Vitals");
        Map data;
        data["version"] = Value{ std::int64_t(1) };
        data["content"] = Value{ characterContent(world) };
        data["name"] = Value{ validCharacterName(name) ? name : std::string(defaultCharacterName) };
        data["class"] = Value{ profile.contains("Class") ? text(profile, "Class") : std::string{} };
        data["level"] = vitals.contains("Level") ? vitals.at("Level") : Value{ 1. };
        data["mechanics"] = Value{ std::move(groups) };
        data["items"] = Value{ std::move(items) };
        data["services"] = Value{ std::move(services) };
        data["records"] = Value{ std::move(definitions) };
        return { character, name, Persistence::serialize(Value{ std::move(data) }) };
    }

    void importCharacter(Persistence::Store existing, WorldSession& world, const CharacterSave& save, sqlite3* staging)
    {
        auto payload = Persistence::deserialize(save.mData);
        auto& data = std::get<Map>(payload.mData);
        if (std::get<std::int64_t>(data.at("version").mData) != 1 || text(data, "content") != characterContent(world)
            || !validCharacterName(text(data, "name")))
            throw std::runtime_error("Incompatible portable character");
        auto mechanics = readMap(existing, simulation, save.mId, "mechanics");
        auto groups = portableGroups(group(data, "mechanics"));
        checkMechanics(groups);
        replaceCharacterFields(mechanics, groups);

        Definitions definitions;
        definitions.prepare(world, group(data, "records"));
        auto services = readMap(existing, inventory, save.mId, "services");
        std::erase_if(services,
            [](const auto& entry) { return entry.first.starts_with("Skill:") || entry.first.starts_with("Spell:"); });
        for (const auto& [key, value] : group(data, "services"))
        {
            if (key.starts_with("Skill:") && std::holds_alternative<double>(value.mData))
                services[key] = value;
            else if (key.starts_with("Spell:") && std::holds_alternative<bool>(value.mData))
            {
                const auto source = "record:" + key.substr(6);
                if (definitions.mStates.contains(source)
                        ? definitions.mStates.at(source).mRecordData->mCollection != "Spells"
                        : !world.inventory().catalog().mSpells.contains(key.substr(6))
                            && !world.inventory().catalog().mMagic.contains("spell:" + key.substr(6)))
                    throw std::runtime_error("Missing spell definition");
                services["Spell:" + definitions.resolve(source).substr(7)] = value;
            }
        }

        std::set<std::string> slots;
        auto& items = std::get<Array>(data.at("items").mData);
        for (auto& value : items)
        {
            auto& item = std::get<Map>(value.mData);
            const auto record = text(item, "record");
            if (definitions.mStates.contains(record)
                    ? !LuaV2::MorrowindRecords::collectionType(definitions.mStates.at(record).mRecordData->mCollection)
                          .isA("ItemRecord")
                    : !world.inventory().prototype(record).mStack)
                throw std::runtime_error("Invalid portable item");
            const auto& slot = text(item, "slot");
            const auto count = std::get<std::int64_t>(item.at("count").mData);
            const auto condition = std::get<std::int64_t>(item.at("condition").mData);
            if (count <= 0 || count > INT32_MAX || condition < -1 || condition > INT32_MAX
                || std::abs(std::get<double>(item.at("charge").mData)) > 100000000 || slot.size() > 64
                || (!slot.empty() && !slots.insert(slot).second) || text(item, "soul").size() > 256)
                throw std::runtime_error("Invalid portable stack");
            item["id"] = Value{ "stack:" + std::to_string(world.inventory().nextId()++) };
            item["record"] = Value{ definitions.resolve(record) };
            item["revision"] = Value{ std::int64_t(1) };
            item["owner"] = item["faction"] = Value{ std::string{} };
            item["private"] = item["attributes"] = Value{ Map{} };
        }

        auto store = staging ? Persistence::Store(*staging) : existing;
        if (staging)
        {
            store.createSchema();
            store.registerNamespace(inventory);
            store.registerNamespace(simulation);
        }
        auto transaction = store.transaction();
        const auto subject = save.mId.toString();
        store.write(simulation, { Scope::Character, subject, "mechanics" }, Value{ std::move(mechanics) });
        store.write(inventory, { Scope::Character, subject, "services" }, Value{ std::move(services) });
        saveCharacterStacks(store, save.mId, items);
        for (bool dependencies : { true, false })
            for (auto& [id, state] : definitions.mStates)
                if (state.mRecordData && (state.mRecordData->mCollection == "Enchantments") == dependencies)
                    world.inventory().publishRecord(state);
        transaction.commit();
        world.graph()->mInventoryDirty = true;
        world.graph()->mSimulationDirty = true;
    }
}
