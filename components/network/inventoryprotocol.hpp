#ifndef NUMIDIUM_NETWORK_INVENTORYPROTOCOL_H
#define NUMIDIUM_NETWORK_INVENTORYPROTOCOL_H

#include <components/luav2/inventorytypes.hpp>
#include <optional>
#include <span>
#include <vector>

namespace Network
{
    std::vector<std::uint8_t> makeInventoryRequest(const LuaV2::InventoryRequest& request);
    std::optional<LuaV2::InventoryRequest> readInventoryRequest(std::span<const std::uint8_t> bytes);
    std::vector<std::uint8_t> makeInventoryTransaction(const LuaV2::InventoryTransaction& event, bool own);
    std::optional<LuaV2::InventoryTransaction> readInventoryTransaction(std::span<const std::uint8_t> bytes);
    std::vector<std::uint8_t> makeInventoryResult(LuaV2::InventoryResult result);
    std::optional<LuaV2::InventoryResult> readInventoryResult(std::span<const std::uint8_t> bytes);
}
#endif
