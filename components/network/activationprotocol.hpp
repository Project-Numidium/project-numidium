#ifndef NUMIDIUM_NETWORK_ACTIVATIONPROTOCOL_H
#define NUMIDIUM_NETWORK_ACTIVATIONPROTOCOL_H

#include "protocol.hpp"

#include <components/luav2/activationtypes.hpp>

#include <bit>
#include <cmath>
#include <optional>

namespace Network
{
    // Actors come from admission. Only the server resolves the target's type.
    struct ActivationRequest
    {
        std::uint32_t mTarget;
        std::uint32_t mExpectedRevision;
        std::uint32_t mSequence;
        LuaV2::InteractionFocus mFocus;
    };

    struct ActivationResult
    {
        std::uint32_t mTarget;
        std::uint32_t mSequence;
        LuaV2::ActivationDecision mDecision;
        LuaV2::ActivationFailure mFailure = LuaV2::ActivationFailure::None;
    };

    constexpr auto makeActivation(ActivationRequest request)
    {
        auto packet = makePacket<headerSize + 29>(MessageType::Activate);
        writeUnsigned(packet.data() + headerSize, request.mTarget);
        writeUnsigned(packet.data() + headerSize + 4, request.mExpectedRevision);
        writeUnsigned(packet.data() + headerSize + 8, request.mSequence);
        writeUnsigned(packet.data() + headerSize + 12, request.mFocus.mMovement);
        if (request.mFocus.mHit)
        {
            packet[headerSize + 16] = 1;
            const auto& point = *request.mFocus.mHit;
            writeUnsigned(packet.data() + headerSize + 17, std::bit_cast<std::uint32_t>(point.mX));
            writeUnsigned(packet.data() + headerSize + 21, std::bit_cast<std::uint32_t>(point.mY));
            writeUnsigned(packet.data() + headerSize + 25, std::bit_cast<std::uint32_t>(point.mZ));
        }
        return packet;
    }

    inline std::optional<ActivationRequest> readActivation(std::span<const std::uint8_t> bytes)
    {
        if (!isPacket(bytes, MessageType::Activate, headerSize + 29))
            return {};
        LuaV2::InteractionFocus focus{ readUnsigned<std::uint32_t>(bytes.data() + headerSize + 12) };
        if (bytes[headerSize + 16] > 1)
            return {};
        if (bytes[headerSize + 16])
        {
            const auto coordinate = [&](int offset) {
                return std::bit_cast<float>(readUnsigned<std::uint32_t>(bytes.data() + headerSize + offset));
            };
            Physics::Point point{ coordinate(17), coordinate(21), coordinate(25) };
            if (!std::isfinite(point.mX) || !std::isfinite(point.mY) || !std::isfinite(point.mZ))
                return {};
            focus.mHit = point;
        }
        return ActivationRequest{ readUnsigned<std::uint32_t>(bytes.data() + headerSize),
            readUnsigned<std::uint32_t>(bytes.data() + headerSize + 4),
            readUnsigned<std::uint32_t>(bytes.data() + headerSize + 8), focus };
    }

    // Only the requester knows this sequence. No destination or object data is sent early.
    constexpr auto makeTravelStarting(std::uint32_t sequence)
    {
        auto packet = makePacket<headerSize + 4>(MessageType::TravelStarting);
        writeUnsigned(packet.data() + headerSize, sequence);
        return packet;
    }

    inline std::optional<std::uint32_t> readTravelStarting(std::span<const std::uint8_t> bytes)
    {
        if (!isPacket(bytes, MessageType::TravelStarting, headerSize + 4))
            return {};
        return readUnsigned<std::uint32_t>(bytes.data() + headerSize);
    }

    constexpr auto makeActivationResult(ActivationResult result)
    {
        auto packet = makePacket<headerSize + 10>(MessageType::ActivationResult);
        writeUnsigned(packet.data() + headerSize, result.mTarget);
        writeUnsigned(packet.data() + headerSize + 4, result.mSequence);
        packet[headerSize + 8] = static_cast<std::uint8_t>(result.mDecision);
        packet.back() = static_cast<std::uint8_t>(result.mFailure);
        return packet;
    }

    inline std::optional<ActivationResult> readActivationResult(std::span<const std::uint8_t> bytes)
    {
        if (!isPacket(bytes, MessageType::ActivationResult, headerSize + 10)
            || bytes.back() > static_cast<std::uint8_t>(LuaV2::ActivationFailure::InvalidAction)
            || bytes[headerSize + 8] > static_cast<std::uint8_t>(LuaV2::ActivationDecision::Standard))
            return {};
        return ActivationResult{ readUnsigned<std::uint32_t>(bytes.data() + headerSize),
            readUnsigned<std::uint32_t>(bytes.data() + headerSize + 4),
            static_cast<LuaV2::ActivationDecision>(bytes[headerSize + 8]), static_cast<LuaV2::ActivationFailure>(bytes.back()) };
    }
}

#endif
