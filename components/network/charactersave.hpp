#ifndef NUMIDIUM_NETWORK_CHARACTERSAVE_H
#define NUMIDIUM_NETWORK_CHARACTERSAVE_H

#include "worldstore.hpp"

namespace Network
{
    // Only the portable portion crosses a world boundary. Per-world mechanics stay in WorldStore.
    struct CharacterSave
    {
        CharacterId mId;
        std::string mName;
        std::vector<std::byte> mData;
        std::optional<WorldId> mSource{};
    };

    constexpr std::size_t maxCharacterBytes = 384 * 1024;
    std::string characterContent(const WorldSession& world);
    std::string characterContent(sqlite3& db);
    std::vector<CharacterSummary> savedCharacters(const std::filesystem::path& root, std::string_view content);
    std::optional<CharacterSave> savedCharacter(
        const std::filesystem::path& root, CharacterId id, std::string_view content);
    void writeCharacter(const std::filesystem::path& root, WorldId world, const CharacterSave& save,
        std::string_view expectedContent = {});
    CharacterSave exportCharacter(Persistence::Store store, const WorldSession& world, const ActivePlayer& player);
    void importCharacter(Persistence::Store store, WorldSession& world, const CharacterSave& save,
        sqlite3* staging = nullptr);
}

#endif
