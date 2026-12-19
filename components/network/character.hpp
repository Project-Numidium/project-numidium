#ifndef NUMIDIUM_NETWORK_CHARACTER_H
#define NUMIDIUM_NETWORK_CHARACTER_H

#include "identity.hpp"

#include <string>
#include <vector>

namespace Network
{
    constexpr std::size_t maxCharacters = 16;
    constexpr std::size_t maxCharacterNameBytes = 64;
    constexpr std::string_view defaultCharacterName = "Player";

    struct Character
    {
        CharacterId mId;
        std::string mName;
        bool mPortable = false;
    };

    // The most recently played character comes first.
    using CharacterList = std::vector<Character>;
    bool validCharacterName(std::string_view name);
}
#endif
