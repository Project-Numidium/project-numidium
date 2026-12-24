#include "inventory.hpp"
#include "morrowindrecords.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace LuaV2
{
    namespace
    {
        using namespace MorrowindRecords;

        std::string text(const Attributes& fields, const std::string& key)
        {
            const auto it = fields.find(key);
            if (it == fields.end())
                return {};
            const auto* value = std::get_if<std::string>(&it->second);
            if (!value || value->size() > 240 || value->find('\0') != std::string::npos)
                throw std::invalid_argument("Invalid text for " + key);
            return *value;
        }

        double number(const Attributes& fields, const std::string& key, double maximum = 1e8)
        {
            const auto it = fields.find(key);
            if (it == fields.end())
                return 0;
            const auto* value = std::get_if<double>(&it->second);
            if (!value || !std::isfinite(*value) || *value < 0 || *value > maximum
                || (key != "Weight" && key != "Capacity" && key != "EnchantCapacity" && std::trunc(*value) != *value))
                throw std::invalid_argument("Invalid number for " + key);
            return *value;
        }

        void validateItem(const Attributes& fields, bool enchantable, bool clothing, bool weapon = false)
        {
            for (const auto& [key, value] : fields)
            {
                if (key == "Name" || key == "Model" || key == "Icon" || (key == "EnchantmentId" && enchantable))
                    text(fields, key);
                else if (key == "EnchantCapacity" && enchantable)
                    number(fields, key);
                else if (key == "Flags" && weapon)
                    number(fields, key, UINT32_MAX);
                else if (key == "Weight" || key == "Value")
                    number(fields, key, clothing && key == "Value" ? UINT16_MAX : 1e8);
                else
                    throw std::invalid_argument("Unsupported item field: " + key);
            }
        }

        void validateMagic(const RecordType& type, Attributes& fields)
        {
            const bool spell = &type == &Spell;
            if (!spell && &type != &Enchantment)
                throw std::invalid_argument("Unsupported record collection");
            for (const auto& [key, value] : fields)
            {
                if (key == "Name" && spell)
                    text(fields, key);
                else if (key == "Type")
                    number(fields, key, spell ? 5 : 3);
                else if (key == "Cost" || key == "Flags" || (!spell && key == "Charge"))
                    number(fields, key);
                else
                    throw std::invalid_argument("Unsupported magic field: " + key);
            }
            fields.try_emplace("Type", 0.);
            fields.try_emplace("Flags", 0.);
            fields.try_emplace("Cost", 0.);
            if (!spell)
                fields.try_emplace("Charge", 0.);
        }

        void validateEffects(const RecordCatalog& records, std::vector<Attributes>& effects, bool potion)
        {
            if (effects.empty() || effects.size() > 8)
                throw std::invalid_argument("Expected one to eight magic effects");
            for (auto& row : effects)
            {
                const auto* effect = records.find(text(row, "EffectId"), "MagicEffects");
                if (!effect)
                    throw std::invalid_argument("Unknown magic effect");
                row["EffectId"] = effect->mId;
                row.try_emplace("SkillId", std::string{});
                row.try_emplace("AttributeId", std::string{});
                const auto skill = text(row, "SkillId");
                const auto attribute = text(row, "AttributeId");
                if (!skill.empty())
                {
                    const auto* target = records.find(skill, "Skills");
                    if (!attribute.empty() || !target)
                        throw std::invalid_argument("Invalid effect skill");
                    row["SkillId"] = target->mId;
                }
                if (!attribute.empty())
                {
                    constexpr std::string_view names[] = { "Strength", "Intelligence", "Willpower", "Agility", "Speed",
                        "Endurance", "Personality", "Luck" };
                    const auto target = std::ranges::find(names, RecordCatalog::key(attribute), RecordCatalog::key);
                    if (target == std::end(names))
                        throw std::invalid_argument("Invalid effect attribute");
                    row["AttributeId"] = std::string(*target);
                }
                if (const auto flags = effect->mFields.find("Flags"); flags != effect->mFields.end())
                {
                    const auto bits = static_cast<unsigned>(std::get<double>(flags->second));
                    const bool requiresSkill = (bits & 1) != 0;
                    const bool requiresAttribute = (bits & 2) != 0;
                    if (requiresSkill != !skill.empty() || requiresAttribute != !attribute.empty())
                        throw std::invalid_argument("Effect target does not match the magic effect");
                }
                row.try_emplace("Max", number(row, "Min"));
                for (const auto* key : { "Range", "Duration", "Area", "Min", "Max" })
                {
                    row.try_emplace(key, 0.);
                    number(row, key, 65535);
                }
                if (row.size() != 8 || number(row, "Range") > (potion ? 0 : 2)
                    || number(row, "Min") > number(row, "Max"))
                    throw std::invalid_argument("Invalid effect parameters");
            }
        }

        MagicSource magicSource(const ObjectState& state)
        {
            MagicSource result{ int(number(state.mAttributes, "Type")), int(number(state.mAttributes, "Cost")) };
            for (const auto& row : state.mRecordData->mEffects)
            {
                const auto stat = text(row, "AttributeId");
                result.mEffects.push_back({ text(row, "EffectId"), stat.empty() ? text(row, "SkillId") : stat,
                    int(number(row, "Range")), int(number(row, "Area")), int(number(row, "Duration")),
                    int(number(row, "Min")), int(number(row, "Max")) });
            }
            return result;
        }

        template <class Map>
        void inherit(Map& map, const std::string& source, const std::string& key)
        {
            if (const auto it = map.find(source); it != map.end())
                map[key] = it->second;
        }
    }

    ObjectState InventorySystem::prepareRecord(RecordDraft draft, bool generated, const ObjectState* dependency)
    {
        if (!mWorld.authority() || mWorld.mEvaluating || !mWorld.mRecords)
            throw std::runtime_error("Cannot create records here");

        const auto& type = collectionType(draft.mCollection);
        const auto& records = *mWorld.mRecords;
        const auto* source = records.find(draft.mSource, draft.mCollection);
        if (!draft.mSource.empty() && !source)
            throw std::invalid_argument("Unknown source record");
        const auto base = source ? "record:" + source->mId : std::string{};
        auto& fields = draft.mFields;
        const bool potion = &type == &Potion;
        if (type.isA("ActorRecord") || &type == &Container)
        {
            if (!source || !mCatalog.mRecords.contains(base) || base == "record:player")
                throw std::invalid_argument("Expected a spawnable NPC, creature or container template");
            for (const auto& [field, value] : fields)
            {
                if (field == "Name")
                    text(fields, field);
                else if (field == "Capacity" && &type == &Container)
                    number(fields, field);
                else
                    throw std::invalid_argument("Unsupported spawn record field: " + field);
            }
        }
        else if (type.isA("ItemRecord"))
        {
            if ((!source && !potion) || (source && !isItemRecord(base)))
                throw std::invalid_argument("Expected a carryable item source");
            validateItem(fields, &type == &Armor || &type == &Clothing || &type == &Weapon || &type == &Book,
                &type == &Clothing, &type == &Weapon);
            if (fields.contains("EnchantmentId"))
            {
                const auto id = "record:" + text(fields, "EnchantmentId");
                if (dependency && dependency->mId == id && dependency->mRecordData->mCollection == "Enchantments")
                    fields["EnchantmentId"] = dependency->mId.substr(7);
                else if (auto enchantment = mWorld.record(id, "Enchantments"))
                    fields["EnchantmentId"] = enchantment->mDefinition->mId;
                else
                    throw std::invalid_argument("Missing enchantment");
            }
            if (!source)
            {
                fields.try_emplace("Weight", 0.);
                fields.try_emplace("Value", 0.);
                fields.try_emplace("Icon", std::string{});
            }
        }
        else
            validateMagic(type, fields);

        if (potion || &type == &Spell || &type == &Enchantment)
        {
            if (draft.mEffects.empty() && source && source->mRows.contains("Effects"))
                draft.mEffects = source->mRows.at("Effects");
            validateEffects(records, draft.mEffects, potion);
        }
        else if (!draft.mEffects.empty())
            throw std::invalid_argument("Unexpected effects");

        const auto name = source && !fields.contains("Name") ? source->mName : text(fields, "Name");
        const auto model = source && !fields.contains("Model") ? source->mModel : text(fields, "Model");
        if (name.empty() && &type != &Enchantment && (!source || fields.contains("Name")))
            throw std::invalid_argument("Missing record name");

        auto data = std::make_shared<RecordData>(RecordData{ draft.mCollection, std::move(draft.mEffects), generated });
        if (generated && draft.mId.empty())
        {
            for (const auto& [key, node] : mWorld.mDynamicRecords)
            {
                const auto& existing = node->mState;
                if (existing.mRecord != base || *existing.mRecordData != *data)
                    continue;
                // Equal brews reuse the first bottle, regardless of the randomized art.
                if (potion && base.empty() && existing.mName == name
                    && number(existing.mAttributes, "Weight") == number(fields, "Weight")
                    && number(existing.mAttributes, "Value") == number(fields, "Value"))
                    return existing;
                if (existing.mAttributes == fields)
                    return existing;
            }
        }

        if (draft.mId.empty())
        {
            do
                draft.mId = "runtime:" + std::to_string(mNextRecord++);
            while (records.contains(draft.mId) || mWorld.find("record:" + draft.mId));
        }
        const auto key = RecordCatalog::key(draft.mId);
        if (key.size() > 96 || key.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_.:-") != std::string::npos
            || records.contains(key) || mWorld.find("record:" + key) || mWorld.mDynamicRecords.size() >= 4096)
            throw std::invalid_argument("Invalid, duplicate or excessive runtime record");
        return { .mId = "record:" + key,
            .mKind = Kind::Record,
            .mName = name,
            .mRecord = base,
            .mModel = model,
            .mRevision = 1,
            .mAttributes = std::move(fields),
            .mRecordData = std::move(data) };
    }

    ObjectPtr InventorySystem::publishRecord(ObjectState state)
    {
        if (auto existing = mWorld.find(state.mId))
            return existing;
        const auto key = state.mId;
        applyRecord(std::move(state));
        return mWorld.find(key);
    }

    ObjectState InventorySystem::restoreRecord(RecordDraft draft, bool generated, bool editable, std::uint32_t revision)
    {
        if (draft.mId.empty() || !revision)
            throw std::invalid_argument("Invalid saved runtime record");
        auto state = prepareRecord(std::move(draft), generated);
        state.mRevision = revision;
        if (editable)
        {
            auto data = std::make_shared<RecordData>(*state.mRecordData);
            data->mMutable = true;
            state.mRecordData = std::move(data);
        }
        return state;
    }

    ObjectPtr InventorySystem::createRecord(
        std::string_view id, const RecordDefinition& source, const Attributes& fields, std::uint32_t revision)
    {
        if (!source.mType->isA("ItemRecord"))
            throw std::invalid_argument("Expected an item record");
        validateItem(fields, false, source.mType == &Clothing);
        return publishRecord(
            restoreRecord({ std::string(source.mType->mCollection), source.mId, fields, {}, std::string(id) }, false,
                true, revision));
    }

    void InventorySystem::updateRecord(const ObjectPtr& record, const Attributes& fields)
    {
        if (!mWorld.authority() || mWorld.mEvaluating || !record || !record->mValid || !record->mDefinition
            || !record->mState.mRecordData || !record->mState.mRecordData->mMutable
            || !mWorld.mDynamicRecords.contains(record->mState.mId) || record->mState.mRevision == UINT32_MAX)
            throw std::runtime_error("Only SERVER can update a runtime record");
        validateItem(fields, false, record->mDefinition->mType == &Clothing);
        auto state = record->mState;
        for (const auto& [name, value] : fields)
            state.mAttributes[name] = value;
        if (state.mAttributes == record->mState.mAttributes)
            return;

        ++state.mRevision;
        applyRecord(std::move(state));
        const auto& item = prototype(record->mState.mId);
        std::set<std::string> owners;
        for (const auto& [id, node] : mWorld.objects())
        {
            if (!node->mState.mStack || node->mState.mRecord != record->mState.mId)
                continue;
            auto stack = node->mState;
            stack.mName = item.mName;
            stack.mModel = item.mModel;
            stack.mStack->mWeight = item.mStack->mWeight;
            ++stack.mRevision;
            if (const auto parent = mWorld.find(stack.mParent); parent && parent->mState.mKind == Kind::Inventory)
                owners.insert(parent->mState.mParent);
            mWorld.put(std::move(stack));
        }
        for (const auto& owner : owners)
            updateLoad(owner);
    }

    void InventorySystem::applyRecord(ObjectState state)
    {
        // Fork the mechanics indexes only when the session publishes its first runtime definition.
        if (!mExtendedCatalog)
            mExtendedCatalog = std::make_unique<InventoryCatalog>(mCatalog);
        auto& data = *mExtendedCatalog;
        const auto& base = state.mRecord;
        const auto& key = state.mId;
        const auto id = key.substr(7);
        const auto& group = state.mRecordData->mCollection;
        const auto& fields = state.mAttributes;
        if (group == "NPCs" || group == "Creatures" || group == "Containers")
        {
            auto holder = mCatalog.mRecords.at(base);
            holder.mRecord = key;
            holder.mName = state.mName;
            if (fields.contains("Capacity"))
                holder.mCapacity = float(number(fields, "Capacity"));
            inherit(data.mActors, base, key);
            inherit(data.mContents, base, key);
            inherit(data.mCombatStats, base, key);
            data.mRecords[key] = std::move(holder);
        }
        else if (group == "Spells")
        {
            auto& spell = data.mMagic["spell:" + id];
            spell = magicSource(state);
            if (spell.mType == 0)
                data.mSpells[id] = { state.mName, spell.mCost };
        }
        else if (group == "Enchantments")
        {
            data.mMagic["enchantment:" + id] = magicSource(state);
            data.mEnchantmentCharges[id] = int(number(fields, "Charge"));
        }
        else
        {
            auto item
                = base.empty() ? ObjectState{ .mKind = Kind::Potion, .mStack = ItemStack{} } : data.mRecords.at(base);
            item.mRecord = key;
            if (fields.contains("Name"))
                state.mName = text(fields, "Name");
            if (fields.contains("Model"))
                state.mModel = text(fields, "Model");
            item.mName = state.mName;
            item.mModel = state.mModel;
            if (fields.contains("Weight"))
                item.mStack->mWeight = float(number(fields, "Weight"));
            inherit(data.mValues, base, key);
            if (fields.contains("Value"))
                data.mValues[key] = int(number(fields, "Value"));
            inherit(data.mCombatStats, base, key);
            inherit(data.mEnchantments, base, key);
            if (fields.contains("EnchantmentId"))
                data.mEnchantments[key] = text(fields, "EnchantmentId");
            if (group == "Potions")
                data.mMagic[key] = magicSource(state);
            else
                inherit(data.mMagic, base, key);
            data.mRecords[key] = std::move(item);
        }
        mWorld.put(std::move(state));
    }
}
