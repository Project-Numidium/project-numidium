#ifndef NUMIDIUM_NETWORK_ACTORPROTOCOL_H
#define NUMIDIUM_NETWORK_ACTORPROTOCOL_H

#include "actor.hpp"
#include "protocol.hpp"

#include <bit>
#include <cmath>
#include <optional>
#include <stdexcept>

namespace Network
{
    // Quantize [-1, 1] to [0, 254]. The midpoint represents exact zero.
    inline std::uint8_t encodeAxis(float axis)
    {
        return static_cast<std::uint8_t>(127 + std::lround(axis * 127));
    }

    inline float decodeAxis(std::uint8_t axis)
    {
        return (axis - 127) / 127.f;
    }

    inline auto makeMovement(MovementIntent movement)
    {
        const auto& input = movement.mInput;
        if (movement.mSequence == 0 || !input.valid())
            throw std::invalid_argument("Invalid movement intent");
        auto packet = makePacket<headerSize + 19>(MessageType::MovePlayer);
        writeUnsigned(packet.data() + headerSize, movement.mSequence);
        packet[headerSize + 4] = encodeAxis(input.mForward);
        packet[headerSize + 5] = encodeAxis(input.mRight);
        packet[headerSize + 6] = (input.mRun ? 1 : 0) | (input.mSneak ? 2 : 0) | (input.mJump ? 4 : 0)
            | (static_cast<unsigned>(input.mStance) << 3) | (input.mThirdPerson ? 0x20 : 0)
            | (input.mBlocking ? 0x40 : 0);
        writeUnsigned(packet.data() + headerSize + 7, std::bit_cast<std::uint32_t>(input.mYaw));
        writeUnsigned(packet.data() + headerSize + 11, std::bit_cast<std::uint32_t>(input.mPitch));
        writeUnsigned(packet.data() + headerSize + 15, movement.mTravelSequence);
        return packet;
    }

    inline std::optional<MovementIntent> readMovement(std::span<const std::uint8_t> bytes)
    {
        if (!isPacket(bytes, MessageType::MovePlayer, headerSize + 19))
            return {};
        const auto sequence = readUnsigned<std::uint32_t>(bytes.data() + headerSize);
        const auto flags = bytes[headerSize + 6];
        if (sequence == 0 || (flags & 0x80) || bytes[headerSize + 4] == 255 || bytes[headerSize + 5] == 255)
            return {};
        const auto forward = decodeAxis(bytes[headerSize + 4]);
        const auto right = decodeAxis(bytes[headerSize + 5]);
        const auto yaw = std::bit_cast<float>(readUnsigned<std::uint32_t>(bytes.data() + headerSize + 7));
        const auto pitch = std::bit_cast<float>(readUnsigned<std::uint32_t>(bytes.data() + headerSize + 11));
        LuaV2::Movement input{ forward, right, (flags & 1) != 0, (flags & 2) != 0, (flags & 4) != 0, yaw, pitch };
        input.mStance = static_cast<LuaV2::Stance>((flags >> 3) & 3);
        input.mThirdPerson = (flags & 0x20) != 0;
        input.mBlocking = (flags & 0x40) != 0;
        if (!input.valid())
            return {};
        return MovementIntent{ sequence, input, readUnsigned<std::uint32_t>(bytes.data() + headerSize + 15) };
    }
}

#endif
