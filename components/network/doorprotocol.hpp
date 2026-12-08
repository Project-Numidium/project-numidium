#ifndef OPENMW_NETWORK_DOORPROTOCOL_H
#define OPENMW_NETWORK_DOORPROTOCOL_H

#include "door.hpp"
#include "protocol.hpp"

#include <optional>

namespace Network
{
    constexpr auto makeActivation(DoorActivation activation)
    {
        auto packet = makePacket<headerSize + 8>(MessageType::ActivateDoor);
        writeUnsigned(packet.data() + headerSize, activation.mId);
        writeUnsigned(packet.data() + headerSize + 4, activation.mExpectedRevision);
        return packet;
    }

    inline std::optional<DoorActivation> readActivation(std::span<const std::uint8_t> bytes)
    {
        if (!isPacket(bytes, MessageType::ActivateDoor, headerSize + 8))
            return {};
        return DoorActivation{ readUnsigned<std::uint32_t>(bytes.data() + headerSize),
            readUnsigned<std::uint32_t>(bytes.data() + headerSize + 4) };
    }

    constexpr auto makeDoorSnapshot(DoorState door)
    {
        auto packet = makePacket<headerSize + 9>(MessageType::DoorSnapshot);
        writeUnsigned(packet.data() + headerSize, door.mId);
        writeUnsigned(packet.data() + headerSize + 4, door.mRevision);
        packet.back() = door.mOpen;
        return packet;
    }

    inline std::optional<DoorState> readDoorSnapshot(std::span<const std::uint8_t> bytes)
    {
        if (!isPacket(bytes, MessageType::DoorSnapshot, headerSize + 9) || bytes.back() > 1)
            return {};
        return DoorState{ readUnsigned<std::uint32_t>(bytes.data() + headerSize),
            readUnsigned<std::uint32_t>(bytes.data() + headerSize + 4), bytes.back() != 0 };
    }
}

#endif
