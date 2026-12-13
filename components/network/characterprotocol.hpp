#ifndef OPENMW_NETWORK_CHARACTERPROTOCOL_H
#define OPENMW_NETWORK_CHARACTERPROTOCOL_H

#include "character.hpp"
#include "identityprotocol.hpp"

namespace Network
{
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
    inline auto makeCharacterList(const CharacterList& characters)
    {
        const auto header = makePacket(MessageType::CharacterList);
        std::vector<std::uint8_t> packet(header.begin(), header.end());
        for (const auto& character : characters)
        {
            const auto& id = character.mId.bytes();
            packet.insert(packet.end(), id.begin(), id.end());
            packet.push_back(static_cast<std::uint8_t>(character.mName.size()));
            packet.insert(packet.end(), character.mName.begin(), character.mName.end());
        }
        return packet;
    }

    inline std::optional<CharacterList> readCharacterList(std::span<const std::uint8_t> bytes)
    {
        if (bytes.size() < headerSize || !isPacket(bytes.first(headerSize), MessageType::CharacterList))
            return {};
        bytes = bytes.subspan(headerSize);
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
        return characters;
    }
}
#endif
