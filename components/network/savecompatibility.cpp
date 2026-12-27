#include "savecompatibility.hpp"
#include "worldsession.hpp"

#include <components/esmloader/worldcontent.hpp>
#include <components/luav2/recordcatalog.hpp>

#include <algorithm>
#include <charconv>
#include <set>
#include <stdexcept>

namespace Network
{
    ContentMapping::ContentMapping(const std::vector<std::string>& saved, std::vector<std::string> current)
        : mFiles(std::move(current))
        , mAdded(mFiles.size(), true)
    {
        for (const auto& file : saved)
        {
            const auto found = std::ranges::find(mFiles, file);
            if (found == mFiles.end())
                mIndices.emplace_back();
            else
            {
                const auto index = found - mFiles.begin();
                mIndices.emplace_back(static_cast<std::uint32_t>(index));
                mAdded[index] = false;
            }
        }
    }

    std::optional<std::uint32_t> ContentMapping::reference(std::uint32_t id) const
    {
        const auto index = id >> 24;
        if (!id || index == 0xff)
            return id; // No placement or allocated by the running world.
        if (index >= mIndices.size() || !mIndices[index] || *mIndices[index] >= 0xff)
            return {};
        return (*mIndices[index] << 24) | (id & 0xffffff);
    }

    bool ContentMapping::added(std::uint32_t id) const
    {
        const auto index = id >> 24;
        return index < mAdded.size() && mAdded[index];
    }

    std::optional<std::string> ContentMapping::object(const std::string& id) const
    {
        const auto start = id.starts_with("inventory:") || id.starts_with("equipment:") ? 10u : 0u;
        if (mExcluded.contains(id.substr(start)))
            return {};
        std::uint32_t value;
        const auto end = id.data() + id.size();
        const auto [ptr, error] = std::from_chars(id.data() + start, end, value);
        if (error != std::errc{} || ptr != end)
            return id;
        if (auto result = reference(value))
            return id.substr(0, start) + std::to_string(*result);
        return {};
    }

    namespace
    {
        using Persistence::Value;
        using Map = Value::Map;
        using Array = Value::Array;

        std::string& field(Map& row, const char* key)
        {
            return std::get<std::string>(row.at(key).mData);
        }

        bool remap(std::string& id, const ContentMapping& mapping)
        {
            auto mapped = mapping.object(id);
            if (!mapped)
                return false;
            id = std::move(*mapped);
            return true;
        }

        template <class F>
        void rekey(Map& fields, F convert)
        {
            Map result;
            for (auto& [key, value] : fields)
            {
                auto name = key;
                if (convert(name, value) && !result.emplace(name, std::move(value)).second)
                    throw std::runtime_error("Duplicate saved reference after content remapping");
            }
            fields.swap(result);
        }

        void remapField(Map& values, const char* name, const ContentMapping& mapping)
        {
            if (auto found = values.find(name); found != values.end())
                if (auto* id = std::get_if<std::string>(&found->second.mData); id && !remap(*id, mapping))
                    values.erase(found);
        }

        // Only map fields that encode placement IDs. Arbitrary script strings and numbers
        // (including record IDs made entirely of digits) are not references.
        void mechanics(Map& groups, const ContentMapping& mapping)
        {
            for (auto& [group, value] : groups)
            {
                if (group == "MWSpeakers" || group == "CrimeDisposition")
                    rekey(std::get<Map>(value.mData), [&](auto& key, Value&) { return remap(key, mapping); });
                else if (group == "JailSentence")
                    remapField(std::get<Map>(value.mData), "Speaker", mapping);
                else if (group.starts_with("Effect") || group.starts_with("Pending"))
                    remapField(std::get<Map>(value.mData), "Caster", mapping);
                else if (group == "MWScript")
                    rekey(std::get<Map>(value.mData), [&](std::string& key, Value&) {
                        if (!key.starts_with("object/"))
                            return true;
                        const auto end = key.find('/', 7);
                        if (end == std::string::npos)
                            return true;
                        auto id = key.substr(7, end - 7);
                        if (!remap(id, mapping))
                            return false;
                        key.replace(7, end - 7, id);
                        return true;
                    });
            }
        }

        bool keepObject(Map& row, WorldSession& world, const ContentMapping& mapping)
        {
            auto& id = field(row, "id");
            auto& cell = field(row, "cell");
            if (!remap(id, mapping))
                return false;
            if (cell.starts_with("cell:") && !world.graph()->find(cell))
                return false;
            auto node = world.graph()->find(id);
            if (!node && row.contains("scenery"))
                node = world.resolveScenery(cell, std::stoul(id));
            const auto& record = field(row, "record");
            if (node)
            {
                if (node->mState.mRecord != record)
                    return false;
            }
            else
            {
                std::uint32_t ref;
                const auto end = id.data() + id.size();
                const auto result = std::from_chars(id.data(), end, ref);
                if (result.ec != std::errc{} || result.ptr != end || ref < 0xff000000u
                    || !world.inventory().catalog().mRecords.contains(record))
                    return false;
            }
            for (const auto name : { "public", "private" })
            {
                auto& values = std::get<Map>(row.at(name).mData);
                for (const auto key : { "Target", "LookTarget", "CombatTarget", "Summoner", "Spawned", "Pursuing" })
                    remapField(values, key, mapping);
            }
            if (row.contains("mechanics"))
                mechanics(std::get<Map>(row.at("mechanics").mData), mapping);
            return true;
        }

        void services(Map& fields, const WorldSession& world, const ContentMapping& mapping)
        {
            const auto& graph = *world.graph();
            rekey(fields, [&](std::string& name, Value&) {
                if (name.starts_with("Disposition:"))
                {
                    auto id = name.substr(12);
                    if (!remap(id, mapping))
                        return false;
                    name = "Disposition:" + id;
                }
                if (!name.starts_with("Spell:") || !graph.mRecords)
                    return true;
                const auto id = name.substr(6);
                return graph.mRecords->find(id, "Spells") || graph.mDynamicRecords.contains("record:" + id);
            });
        }
    }

    void reconcileSimulation(Persistence::Store store, WorldSession& world, ContentMapping& mapping)
    {
        const Persistence::Schema schema{ { Persistence::Domain::Game, "simulation" }, 1 };
        store.registerNamespace(schema);
        const auto keys = store.keys(schema);
        // A plugin update may reuse a local ID for a different object. Do not give that
        // replacement the former occupant's inventory, script locals or visibility rules.
        for (const auto& key : keys)
        {
            if (!key.mName.starts_with("objects."))
                continue;
            const auto page = store.read(schema, key);
            for (const auto& entry : std::get<Array>(page->mData))
            {
                const auto& row = std::get<Map>(entry.mData);
                const auto& id = std::get<std::string>(row.at("id").mData);
                const auto mapped = mapping.object(id);
                if (!mapped)
                    continue;
                const auto node = world.graph()->find(*mapped);
                if (node && node->mState.mRecord != std::get<std::string>(row.at("record").mData))
                    mapping.exclude(id);
            }
        }
        for (const auto& key : keys)
        {
            const bool objects = key.mName.starts_with("objects.");
            const bool policies = key.mName.starts_with("replication.");
            if (!objects && !policies && key.mName != "mechanics" && !key.mName.starts_with("local."))
                continue;
            auto page = store.read(schema, key).value();
            if (!objects && !policies)
                mechanics(std::get<Map>(page.mData), mapping);
            else
                std::erase_if(std::get<Array>(page.mData), [&](Value& entry) {
                    auto& row = std::get<Map>(entry.mData);
                    if (objects)
                        return !keepObject(row, world, mapping);
                    if (!remap(field(row, "id"), mapping))
                        return true;
                    rekey(std::get<Map>(row.at("variants").mData),
                        [&](auto&, Value& variant) { return remap(std::get<std::string>(variant.mData), mapping); });
                    return false;
                });
            store.write(schema, key, page);
        }
    }

    void reconcileInventory(Persistence::Store store, WorldSession& world, const ContentMapping& mapping)
    {
        const Persistence::Schema schema{ { Persistence::Domain::Game, "inventory" }, 1 };
        const auto& graph = *world.graph();
        for (const auto& key : store.keys(schema))
        {
            if (key.mName != "contents" && key.mName != "services" && !key.mName.starts_with("items."))
                continue;
            auto page = store.read(schema, key).value();
            if (key.mName == "contents")
            {
                auto& data = std::get<Map>(page.mData);
                if (data.contains("cells"))
                    std::erase_if(std::get<Array>(data.at("cells").mData),
                        [&](const Value& name) { return !graph.find(std::get<std::string>(name.mData)); });
                for (const auto name : { "resolved", "merchants" })
                    if (data.contains(name))
                        rekey(std::get<Map>(data.at(name).mData), [&](auto& id, Value& value) {
                            if (!remap(id, mapping) || !graph.find(id))
                                return false;
                            if (auto* fields = std::get_if<Map>(&value.mData))
                                services(*fields, world, mapping);
                            return true;
                        });
            }
            else if (key.mName == "services")
                services(std::get<Map>(page.mData), world, mapping);
            else
                std::erase_if(std::get<Array>(page.mData), [&](Value& entry) {
                    auto& row = std::get<Map>(entry.mData);
                    const auto& record = field(row, "record");
                    if (!world.inventory().isItemRecord(record) || !remap(field(row, "id"), mapping))
                        return true;
                    if (row.contains("parent"))
                    {
                        auto& parent = field(row, "parent");
                        auto& ref = std::get<std::int64_t>(row.at("reference").mData);
                        if (!std::in_range<std::uint32_t>(ref))
                            throw std::runtime_error("Invalid saved item reference");
                        const auto mapped = mapping.reference(static_cast<std::uint32_t>(ref));
                        if (!mapped || !remap(parent, mapping) || !graph.find(parent))
                            return true;
                        ref = *mapped;
                        if (ref && ref < 0xff000000u)
                        {
                            const auto& initial = world.initialItems();
                            auto it = initial.find(*mapped);
                            if (it == initial.end() || it->second != record)
                                return true;
                        }
                    }
                    auto& soul = field(row, "soul");
                    if (!soul.empty() && graph.mRecords && !graph.mRecords->find(soul, "Creatures"))
                        soul.clear();
                    return false;
                });
            store.write(schema, key, page);
        }
    }
}
