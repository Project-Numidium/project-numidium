#pragma once

#include "runtime.hpp"
#include <components/luav2/inventory.hpp>

namespace MWScriptServer
{
    void updateStartingStats(const LuaV2::InventoryCatalog& inventory, const ObjectPtr& actor);
    bool selectClass(LuaV2::World& world, const Catalog& catalog, const ObjectPtr& actor,
        const std::vector<std::string>& fields);
}
