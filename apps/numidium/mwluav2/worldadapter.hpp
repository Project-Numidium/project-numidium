#ifndef NUMIDIUM_MWLUAV2_WORLDADAPTER_HPP
#define NUMIDIUM_MWLUAV2_WORLDADAPTER_HPP

#include <components/esm/formid.hpp>
#include <components/luav2/world.hpp>

#include <set>

namespace MWWorld
{
    class CellStore;
    class Ptr;
}

namespace LuaV2
{
    // The engine keeps native references. Scripts and client snapshots only receive IDs.
    class WorldAdapter
    {
    public:
        std::shared_ptr<World> createWorld();
        MWWorld::Ptr resolve(const ObjectState& object) const;
        bool openContainer(World& world, const std::string& id);
        void update(World& world, const std::string& character);

    private:
        void syncInventory(World& world);
        bool executeInventory(World& world, std::string_view actor, const InventoryRequest& request, bool privileged);
        std::map<std::string, ESM::FormId> mReferences;
        std::set<std::string> mStacks;
        std::string mOpenContainer;
        std::string mLastContainer;
        void setDoorOpen(World& world, const ObjectState& state, bool open);
        std::set<MWWorld::CellStore*, std::less<>> mCells;
        std::size_t mRevision = 0;
        std::map<std::string, ESM::FormId> mMoving;
    };
}

#endif
