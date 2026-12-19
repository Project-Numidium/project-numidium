#ifndef NUMIDIUM_COMPONENTS_ESMLOADER_INVENTORY_H
#define NUMIDIUM_COMPONENTS_ESMLOADER_INVENTORY_H

#include <components/esm3/cellref.hpp>
#include <components/esm3/esmreader.hpp>
#include <components/luav2/inventory.hpp>

namespace MWScriptServer { struct Catalog; }

namespace ESM
{
    struct Container;
    struct NPC;
}
namespace EsmLoader
{
    void readContainer(LuaV2::InventoryCatalog& catalog, const ESM::Container& record, bool deleted);
    void readNpc(LuaV2::InventoryCatalog& catalog, const ESM::NPC& record, bool deleted);
    bool readInventoryRecord(LuaV2::InventoryCatalog& catalog, ESM::ESMReader& reader, ESM::NAME name,
        MWScriptServer::Catalog& scripts);
    void placeInventoryObject(const LuaV2::InventoryCatalog& catalog,
        std::vector<LuaV2::ObjectState>& objects, const ESM::CellRef& ref, const std::string& cell);
}
#endif
