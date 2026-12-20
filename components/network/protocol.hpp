#ifndef NUMIDIUM_NETWORK_PROTOCOL_H
#define NUMIDIUM_NETWORK_PROTOCOL_H

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>

namespace Network
{
    enum class MessageType : std::uint8_t
    {
        Hello = 1,
        Welcome = 2,
        Activate = 3,
        ObjectUpdate = 4,
        MovePlayer = 5,
        ObjectRemoved = 6,
        PlayerAssigned = 7,
        SnapshotEnd = 8,
        CharacterList = 9,
        CreateCharacter = 10,
        SelectCharacter = 11,
        CharacterRejected = 12,
        ActivationResult = 13,
        InventoryRequest = 14,
        InventoryResult = 15,
        InteractionChoice = 16,
        CombatRequest = 17,
        Spellbook = 18,
        CellRegion = 19,
        ObjectDelta = 20,
        RemoteEvent = 21,
        Activated = 22,
        TravelStarting = 23,
        SpeechFinished = 24,
        InventoryTransaction = 25,
        CharacterPolicy = 26,
        PortableCharacter = 27,
        Leave = 28,
    };

    using ContentFingerprint = std::array<std::uint8_t, 32>;
    inline constexpr std::uint16_t protocolVersion = 39;
    inline constexpr std::size_t headerSize = 7;

    template <std::size_t Size = headerSize>
    constexpr std::array<std::uint8_t, Size> makePacket(MessageType type)
    {
        return { 'O', 'M', 'N', 'X', static_cast<std::uint8_t>(protocolVersion >> 8),
            static_cast<std::uint8_t>(protocolVersion), static_cast<std::uint8_t>(type) };
    }

    inline bool isPacket(std::span<const std::uint8_t> data, MessageType type, std::size_t size = headerSize)
    {
        return size >= headerSize && data.size() == size && std::ranges::equal(data.first(headerSize), makePacket(type));
    }

    template <class UInt>
    constexpr void writeUnsigned(std::uint8_t* out, UInt value)
    {
        for (std::size_t i = sizeof(value); i > 0; --i)
        {
            out[i - 1] = static_cast<std::uint8_t>(value);
            value >>= 8;
        }
    }

    template <class UInt>
    constexpr UInt readUnsigned(const std::uint8_t* in)
    {
        UInt value = 0;
        for (std::size_t i = 0; i < sizeof(value); ++i)
            value = (value << 8) | in[i];
        return value;
    }
}

#endif
