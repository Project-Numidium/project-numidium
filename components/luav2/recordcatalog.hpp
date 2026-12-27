#ifndef NUMIDIUM_COMPONENTS_LUAV2_RECORDCATALOG_H
#define NUMIDIUM_COMPONENTS_LUAV2_RECORDCATALOG_H

#include "interaction.hpp"

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace LuaV2
{
    struct SessionRules;

    struct RecordType
    {
        std::string_view mCollection;
        std::string_view mClass;
        const RecordType* mParent;

        bool isA(std::string_view name) const;
    };

    inline constexpr RecordType recordBase{ {}, "Record", nullptr };
    inline constexpr RecordType worldObjectRecord{ {}, "WorldObjectRecord", &recordBase };
    inline constexpr RecordType actorRecord{ {}, "ActorRecord", &worldObjectRecord };
    inline constexpr RecordType itemRecord{ {}, "ItemRecord", &worldObjectRecord };

    // Definitions contain content data only. No cell, inventory or renderer needs to be active.
    struct RecordDefinition
    {
        const RecordType* mType;
        std::string mId;
        std::string mName;
        std::string mModel;
        Attributes mFields;
        std::map<std::string, std::vector<Value>, std::less<>> mArrays;
        std::map<std::string, std::vector<Attributes>, std::less<>> mRows;
    };

    class RecordCatalog
    {
    public:
        explicit RecordCatalog(const SessionRules* rules = nullptr)
            : mSessionRules(rules)
        {
        }
        const SessionRules* sessionRules() const { return mSessionRules; }
        RecordCatalog(const RecordCatalog&) = delete;
        RecordCatalog& operator=(const RecordCatalog&) = delete;
        bool contains(std::string_view id) const { return mIndex.contains(key(id)); }

        using Collection = std::map<std::string, RecordDefinition, std::less<>>;
        void insert(RecordDefinition record);
        void erase(const RecordType& type, std::string_view id);
        const Collection& collection(std::string_view name) const;
        const RecordDefinition* find(std::string_view id, std::string_view collection = {}) const;
        static std::string key(std::string_view id);

    private:
        const SessionRules* const mSessionRules;
        std::map<std::string_view, Collection> mCollections;
        // Morrowind shares IDs between some unrelated record types.
        std::map<std::string, std::vector<const RecordDefinition*>, std::less<>> mIndex;
    };
}

#endif
