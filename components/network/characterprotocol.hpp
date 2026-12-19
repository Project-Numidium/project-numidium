#ifndef NUMIDIUM_NETWORK_CHARACTERPROTOCOL_H
#define NUMIDIUM_NETWORK_CHARACTERPROTOCOL_H

#include "character.hpp"
#include "identityprotocol.hpp"

namespace Network
{
    inline auto characterPacket(CharacterId id, std::span<const std::byte> data)
    {
        const auto header = makePacket(MessageType::PortableCharacter);
        std::vector<std::uint8_t> packet(header.begin(), header.end());
        packet.insert(packet.end(), id.bytes().begin(), id.bytes().end());
        const auto* start = reinterpret_cast<const std::uint8_t*>(data.data());
        packet.insert(packet.end(), start, start + data.size());
        return packet;
    }

    inline auto makeSelectCharacter(CharacterId id)
    {
        auto packet = makePacket<headerSize + uuidSize>(MessageType::SelectCharacter);
        std::ranges::copy(id.bytes(), packet.begin() + headerSize);
        return packet;
    }

    inline std::optional<CharacterId> readSelectCharacter(std::span<const std::uint8_t> bytes)
    {
        if (!isPacket(bytes, MessageType::SelectCharacter, headerSize + uuidSize))
            return {};
        return CharacterId::fromBytes(bytes.subspan(headerSize));
    }

    inline auto makeCreateCharacter(std::string_view name)
    {
        const auto header = makePacket(MessageType::CreateCharacter);
        std::vector<std::uint8_t> packet(header.begin(), header.end());
        packet.insert(packet.end(), name.begin(), name.end());
        return packet;
    }

    inline std::optional<std::string_view> readCreateCharacter(std::span<const std::uint8_t> bytes)
    {
        if (bytes.size() < headerSize || bytes.size() > headerSize + maxCharacterNameBytes
            || !isPacket(bytes.first(headerSize), MessageType::CreateCharacter))
            return {};
        return std::string_view(reinterpret_cast<const char*>(bytes.data() + headerSize), bytes.size() - headerSize);
    }

    // Each entry is a UUID followed by a byte count and UTF-8 name. No account or world state is sent.
    inline auto makeCharacterList(const CharacterList& characters, std::string_view worldName = {})
    {
        const auto header = makePacket(MessageType::CharacterList);
        std::vector<std::uint8_t> packet(header.begin(), header.end());
        if (!worldName.empty() && !validCharacterName(worldName))
            worldName = {};
        packet.push_back(static_cast<std::uint8_t>(worldName.size()));
        packet.insert(packet.end(), worldName.begin(), worldName.end());
        for (const auto& character : characters)
        {
            const auto& id = character.mId.bytes();
            packet.insert(packet.end(), id.begin(), id.end());
            packet.push_back(static_cast<std::uint8_t>(character.mName.size()));
            packet.insert(packet.end(), character.mName.begin(), character.mName.end());
        }
        return packet;
    }

    inline std::optional<CharacterList> readCharacterList(std::span<const std::uint8_t> bytes, std::string* worldName = nullptr)
    {
        if (bytes.size() < headerSize || !isPacket(bytes.first(headerSize), MessageType::CharacterList))
            return {};
        bytes = bytes.subspan(headerSize);
        if (bytes.empty() || bytes.size() <= bytes.front())
            return {};
        const std::string_view title(reinterpret_cast<const char*>(bytes.data() + 1), bytes.front());
        if (!title.empty() && !validCharacterName(title))
            return {};
        bytes = bytes.subspan(1 + bytes.front());
        CharacterList characters;
        while (!bytes.empty())
        {
            if (characters.size() >= maxCharacters || bytes.size() <= uuidSize)
                return {};
            const auto id = CharacterId::fromBytes(bytes.first(uuidSize));
            const auto length = bytes[uuidSize];
            bytes = bytes.subspan(uuidSize + 1);
            if (!id || length > bytes.size() || std::ranges::find(characters, *id, &Character::mId) != characters.end())
                return {};
            std::string name(reinterpret_cast<const char*>(bytes.data()), length);
            if (!validCharacterName(name))
                return {};
            characters.push_back({ *id, std::move(name) });
            bytes = bytes.subspan(length);
        }
        if (worldName)
            *worldName = title;
        return characters;
    }
}
#endif
