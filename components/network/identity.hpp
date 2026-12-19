#ifndef NUMIDIUM_NETWORK_IDENTITY_H
#define NUMIDIUM_NETWORK_IDENTITY_H

#include <array>
#include <compare>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace Network
{
    // The wire uses 16 bytes and the profile uses canonical UUID text. Tags keep unrelated keys distinct.
    template <class Tag>
    class PersistentId
    {
    public:
        using Bytes = std::array<std::uint8_t, 16>;

        static PersistentId generate();
        static std::optional<PersistentId> parse(std::string_view value);
        static std::optional<PersistentId> fromBytes(std::span<const std::uint8_t> bytes);

        std::string toString() const;
        const Bytes& bytes() const { return mBytes; }
        auto operator<=>(const PersistentId&) const = default;

    private:
        explicit PersistentId(Bytes bytes)
            : mBytes(bytes)
        {
        }

        Bytes mBytes;
    };

    using AccountId = PersistentId<struct AccountTag>;
    using WorldId = PersistentId<struct WorldTag>;
    using SnapshotId = PersistentId<struct SnapshotTag>;
    using CharacterId = PersistentId<struct CharacterTag>;

    // Local profile for private games and loopback. Remote accounts are derived from authenticated keys.
    AccountId loadOrCreateAccountId(const std::filesystem::path& userData);
}

#endif
