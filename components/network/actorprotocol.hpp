#ifndef OPENMW_NETWORK_ACTORPROTOCOL_H
#define OPENMW_NETWORK_ACTORPROTOCOL_H

#include "actor.hpp"
#include "protocol.hpp"

#include <bit>
#include <optional>

namespace Network
{
    constexpr auto makeMovement(MovementIntent movement)
    {
        auto packet = makePacket<headerSize + 6>(MessageType::MovePlayer);
        writeUnsigned(packet.data() + headerSize, movement.mSequence);
        packet[headerSize + 4] = static_cast<std::uint8_t>(movement.mX);
        packet[headerSize + 5] = static_cast<std::uint8_t>(movement.mY);
        return packet;
    }

    inline std::optional<MovementIntent> readMovement(std::span<const std::uint8_t> bytes)
    {
        if (!isPacket(bytes, MessageType::MovePlayer, headerSize + 6)
            || bytes[headerSize + 4] > static_cast<std::uint8_t>(MoveAxis::Positive)
            || bytes[headerSize + 5] > static_cast<std::uint8_t>(MoveAxis::Positive))
            return {};
        const auto sequence = readUnsigned<std::uint32_t>(bytes.data() + headerSize);
        if (sequence == 0)
            return {};
        return MovementIntent{ sequence, static_cast<MoveAxis>(bytes[headerSize + 4]),
            static_cast<MoveAxis>(bytes[headerSize + 5]) };
    }

    constexpr auto makeActorSnapshot(ActorState actor)
    {
        auto packet = makePacket<headerSize + 16>(MessageType::ActorSnapshot);
        writeUnsigned(packet.data() + headerSize, actor.mId);
        writeUnsigned(packet.data() + headerSize + 4, std::bit_cast<std::uint32_t>(actor.mX));
        writeUnsigned(packet.data() + headerSize + 8, std::bit_cast<std::uint32_t>(actor.mY));
        writeUnsigned(packet.data() + headerSize + 12, actor.mMovementSequence);
        return packet;
    }

    inline std::optional<ActorState> readActorSnapshot(std::span<const std::uint8_t> bytes)
    {
        if (!isPacket(bytes, MessageType::ActorSnapshot, headerSize + 16))
            return {};
        const auto* payload = bytes.data() + headerSize;
        return ActorState{ readUnsigned<ActorId>(payload),
            std::bit_cast<std::int32_t>(readUnsigned<std::uint32_t>(payload + 4)),
            std::bit_cast<std::int32_t>(readUnsigned<std::uint32_t>(payload + 8)),
            readUnsigned<std::uint32_t>(payload + 12) };
    }

    constexpr auto makeActorMessage(MessageType type, ActorId id)
    {
        auto packet = makePacket<headerSize + 4>(type);
        writeUnsigned(packet.data() + headerSize, id);
        return packet;
    }

    inline std::optional<ActorId> readActorMessage(std::span<const std::uint8_t> bytes, MessageType type)
    {
        if (!isPacket(bytes, type, headerSize + 4))
            return {};
        return readUnsigned<ActorId>(bytes.data() + headerSize);
    }
}

#endif
