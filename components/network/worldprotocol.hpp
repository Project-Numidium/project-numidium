#ifndef NUMIDIUM_NETWORK_WORLDPROTOCOL_H
#define NUMIDIUM_NETWORK_WORLDPROTOCOL_H

#include "protocol.hpp"
#include <components/luav2/world.hpp>
#include <set>

namespace Network
{
    // The native renderer may keep a cell loaded after the server stops sending its objects.
    std::vector<std::uint8_t> makeCellRegion(const std::set<std::string>& cells);
    std::optional<std::set<std::string>> readCellRegion(std::span<const std::uint8_t> packet);

    std::vector<std::uint8_t> makeActivated(const LuaV2::ActivationEvent& event);
    bool receiveActivated(std::span<const std::uint8_t> packet, LuaV2::World& world);

    struct ObjectUpdate
    {
        LuaV2::ObjectState mState;
        bool mRemoved = false;
        bool mSuppressed = false;
    };

    std::vector<std::uint8_t> makeObjectUpdate(const LuaV2::ObjectState& state, bool removed, std::string_view viewer,
        bool suppressed = false, double motionTime = 0);
    std::vector<std::uint8_t> makeObjectDelta(
        const LuaV2::ObjectState& previous, const LuaV2::ObjectState& current, std::string_view viewer, double motionTime = 0);
    std::optional<ObjectUpdate> readObjectUpdate(std::span<const std::uint8_t> packet, const LuaV2::World* world = nullptr);
    std::vector<std::uint8_t> makeRemoteEvent(const LuaV2::RemoteMessage& event);
    std::optional<LuaV2::RemoteMessage> readRemoteEvent(std::span<const std::uint8_t> packet);
}

#endif
