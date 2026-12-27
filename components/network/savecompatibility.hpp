#pragma once

#include <components/persistence/store.hpp>

#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace Network
{
    class WorldSession;

    // Mapping is from a particular save's ordered manifest, never from the most recent snapshot.
    class ContentMapping
    {
    public:
        ContentMapping(const std::vector<std::string>& saved, std::vector<std::string> current);
        std::optional<std::uint32_t> reference(std::uint32_t id) const;
        std::optional<std::string> object(const std::string& id) const;
        void exclude(const std::string& id) { mExcluded.insert(id); }
        bool added(std::uint32_t id) const;
        const auto& files() const { return mFiles; }

    private:
        std::vector<std::string> mFiles;
        std::vector<std::optional<std::uint32_t>> mIndices;
        std::vector<bool> mAdded;
        std::set<std::string> mExcluded;
    };

    void reconcileInventory(Persistence::Store store, WorldSession& world, const ContentMapping& mapping);
    void reconcileSimulation(Persistence::Store store, WorldSession& world, ContentMapping& mapping);
}
