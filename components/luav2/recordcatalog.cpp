#include "recordcatalog.hpp"

#include <components/misc/strings/lower.hpp>

#include <algorithm>

namespace LuaV2
{
    bool RecordType::isA(std::string_view name) const
    {
        for (const RecordType* type = this; type; type = type->mParent)
            if (type->mClass == name)
                return true;
        return name == "Object";
    }

    std::string RecordCatalog::key(std::string_view id)
    {
        return Misc::StringUtils::lowerCase(id);
    }

    void RecordCatalog::insert(RecordDefinition record)
    {
        const auto id = key(record.mId);
        auto& records = mCollections[record.mType->mCollection];
        auto [it, added] = records.insert_or_assign(id, std::move(record));
        if (added)
            mIndex[id].push_back(&it->second);
    }

    void RecordCatalog::erase(const RecordType& type, std::string_view id)
    {
        auto& records = mCollections[type.mCollection];
        auto it = records.find(key(id));
        if (it == records.end())
            return;
        auto index = mIndex.find(it->first);
        std::erase(index->second, &it->second);
        if (index->second.empty())
            mIndex.erase(index);
        records.erase(it);
    }

    const RecordCatalog::Collection& RecordCatalog::collection(std::string_view name) const
    {
        static const Collection empty;
        auto it = mCollections.find(name);
        return it == mCollections.end() ? empty : it->second;
    }

    const RecordDefinition* RecordCatalog::find(std::string_view id, std::string_view group) const
    {
        const auto it = mIndex.find(key(id));
        if (it == mIndex.end())
            return nullptr;
        const RecordDefinition* match = nullptr;
        for (const auto* record : it->second)
        {
            if (!group.empty())
            {
                if (record->mType->mCollection == group)
                    return record;
                continue;
            }
            if (record->mType->isA("WorldObjectRecord"))
                return record;
            match = record;
        }
        return it->second.size() == 1 ? match : nullptr;
    }
}
