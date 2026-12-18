#include "classselection.hpp"

#include <components/esm/attr.hpp>
#include <components/esm3/loadclas.hpp>
#include <components/luav2/inventory.hpp>
#include <components/misc/utf8stream.hpp>

#include <algorithm>

namespace MWScriptServer
{
    namespace
    {
        bool validText(std::string_view text, bool multiline)
        {
            Utf8Stream stream(text);
            while (!stream.eof())
            {
                const auto start = stream.current();
                const auto ch = stream.consume();
                const bool lineBreak = multiline && (ch == '\n' || ch == '\r' || ch == '\t');
                if ((!lineBreak && ch < 32) || (ch >= 127 && ch <= 159)
                    || (ch >= 0xd800 && ch <= 0xdfff) || ch > 0x10ffff)
                    return false;
                const auto width = ch < 0x80 ? 1 : ch < 0x800 ? 2 : ch < 0x10000 ? 3 : 4;
                if (stream.current() - start != width)
                    return false;
            }
            return true;
        }

        bool readCustomClass(const LuaV2::InventoryCatalog& inventory, const std::vector<std::string>& fields,
            Attributes& result)
        {
            // Name, description, specialization, two favorites, five major and five minor skills.
            if (fields.size() != 15)
                return false;
            const auto& name = fields[0];
            if (name.empty() || name.size() > 64 || name.front() == ' ' || name.back() == ' '
                || !validText(name, false) || fields[1].size() > LuaV2::InteractionChoice::MaxFieldBytes
                || !validText(fields[1], true))
                return false;

            const auto& specs = ESM::Class::specializationIndexToLuaId;
            const auto spec = std::ranges::find(specs, fields[2]);
            if (spec == specs.end() || fields[3] == fields[4])
                return false;
            for (int i : { 3, 4 })
            {
                bool valid = false;
                for (int j = 0; j < ESM::Attribute::Length; ++j)
                    if (ESM::Attribute::indexToRefId(j).getRefIdString() == fields[i])
                        valid = true;
                if (!valid)
                    return false;
                result["Favorite" + fields[i]] = true;
                result["Attribute" + std::to_string(i - 3)] = fields[i];
            }

            std::set<std::string> selected;
            for (int i = 5; i < 15; ++i)
            {
                if (!inventory.mSkillUse.contains(fields[i]) || !inventory.mGoverningAttributes.contains(fields[i])
                    || !selected.insert(fields[i]).second)
                    return false;
                const std::string group = i < 10 ? "Major" : "Minor";
                result[group + fields[i]] = true;
                result[group + std::to_string(i % 5)] = fields[i];
            }
            result["Description"] = fields[1];
            result["Specialization"] = double(spec - specs.begin());
            result["Custom"] = true;
            return true;
        }
    }

    bool selectClass(LuaV2::World& world, const Catalog& catalog, const ObjectPtr& actor,
        const std::vector<std::string>& fields)
    {
        if (!world.mInventorySystem)
            return false;
        const auto& inventory = world.mInventorySystem->catalog();
        Attributes selected;
        if (fields.size() == 1)
        {
            const auto classes = catalog.mOptions.find("Class");
            const auto record = inventory.mCombatStats.find("class:" + fields[0]);
            if (classes == catalog.mOptions.end() || !classes->second.contains(fields[0])
                || record == inventory.mCombatStats.end())
                return false;
            selected = record->second;
        }
        else if (!readCustomClass(inventory, fields, selected))
            return false;

        actor->mMechanics["MWProfile"]["Class"] = fields[0];
        actor->mMechanics["MWClass"] = std::move(selected);
        updateStartingStats(inventory, actor);
        return true;
    }

    void updateStartingStats(const LuaV2::InventoryCatalog& inventory, const ObjectPtr& actor)
    {
        // Rebuild base values when either the race or the class changes.
        auto& selected = actor->mMechanics.at("MWClass");
        auto& profile = actor->mMechanics["MWProfile"];
        const auto race = profile.find("Race");
        const auto base = inventory.mCombatStats.find(
            "race:" + (race == profile.end() ? std::string{} : std::get<std::string>(race->second)));
        const auto raceValue = [&](const std::string& key, double fallback) {
            if (base != inventory.mCombatStats.end() && base->second.contains(key))
                return std::get<double>(base->second.at(key));
            return fallback;
        };
        const auto player = inventory.mActors.find("record:player");
        const std::string sex = profile.contains("Female") && profile.at("Female") == LuaV2::Value(true)
            ? "Female" : "Male";
        for (int i = 0; i < ESM::Attribute::Length; ++i)
        {
            const auto id = ESM::Attribute::indexToRefId(i).getRefIdString();
            const double initial = player != inventory.mActors.end() && player->second.mAttributes.contains(id)
                ? player->second.mAttributes.at(id) : 0;
            selected[id] = raceValue(sex + id, initial) + (selected.contains("Favorite" + id) ? 10 : 0);
        }
        for (const auto& [id, attribute] : inventory.mGoverningAttributes)
        {
            double value = 5 + raceValue(id, 0);
            if (base == inventory.mCombatStats.end() && player != inventory.mActors.end()
                && player->second.mSkills.contains(id))
                value = player->second.mSkills.at(id);
            if (selected.contains("Major" + id))
                value += 25;
            if (selected.contains("Minor" + id))
                value += 10;
            if (inventory.mSkillUse.at("Specialization:" + id) == std::get<double>(selected.at("Specialization")))
                value += 5;
            selected[id] = value;
        }
    }
}
