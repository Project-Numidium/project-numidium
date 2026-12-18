#include "identity.hpp"

#include <algorithm>
#include <charconv>
#include <fstream>
#include <random>
#include <stdexcept>
#include <type_traits>

namespace Network
{
    template <class Tag>
    PersistentId<Tag> PersistentId<Tag>::generate()
    {
        Bytes bytes;
        std::random_device source;
        std::uniform_int_distribution<unsigned> octet(0, 255);
        for (auto& byte : bytes)
            byte = static_cast<std::uint8_t>(octet(source));
        bytes[6] = (bytes[6] & 0x0f) | 0x40;
        bytes[8] = (bytes[8] & 0x3f) | 0x80;
        return PersistentId(bytes);
    }

    template <class Tag>
    std::optional<PersistentId<Tag>> PersistentId<Tag>::fromBytes(std::span<const std::uint8_t> bytes)
    {
        if (bytes.size() != Bytes{}.size() || (bytes[8] & 0xc0) != 0x80)
            return {};
        // Only authenticated accounts use UUIDv8. All randomly generated IDs use v4.
        const int version = bytes[6] >> 4;
        if (version != 4 && !(std::is_same_v<Tag, AccountTag> && version == 8))
            return {};
        Bytes result;
        std::ranges::copy(bytes, result.begin());
        return PersistentId(result);
    }

    template <class Tag>
    std::string PersistentId<Tag>::toString() const
    {
        constexpr std::string_view hex = "0123456789abcdef";
        std::string result;
        result.reserve(36);
        for (std::size_t i = 0; i < mBytes.size(); ++i)
        {
            if (i == 4 || i == 6 || i == 8 || i == 10)
                result += '-';
            result += hex[mBytes[i] >> 4];
            result += hex[mBytes[i] & 15];
        }
        return result;
    }

    template <class Tag>
    std::optional<PersistentId<Tag>> PersistentId<Tag>::parse(std::string_view value)
    {
        if (value.size() != 36)
            return {};
        Bytes bytes;
        const char* next = value.data();
        for (std::size_t i = 0; i < bytes.size(); ++i)
        {
            if ((i == 4 || i == 6 || i == 8 || i == 10) && *next++ != '-')
                return {};
            const auto [end, error] = std::from_chars(next, next + 2, bytes[i], 16);
            if (error != std::errc{} || end != next + 2)
                return {};
            next = end;
        }
        return fromBytes(bytes);
    }

    template class PersistentId<AccountTag>;
    template class PersistentId<WorldTag>;
    template class PersistentId<CharacterTag>;
    template class PersistentId<SnapshotTag>;

    AccountId loadOrCreateAccountId(const std::filesystem::path& userData)
    {
        const auto path = userData / "multiplayer-account.id";
        if (!std::filesystem::exists(path))
        {
            // Publish a complete ID without replacing one created by a second client.
            const auto id = AccountId::generate();
            const auto temporary = userData / (id.toString() + ".tmp");
            try
            {
                std::ofstream output;
                output.exceptions(std::ios::failbit | std::ios::badbit);
                output.open(temporary);
                output << id.toString() << '\n';
                output.close();
                std::filesystem::copy_file(temporary, path, std::filesystem::copy_options::skip_existing);
                std::filesystem::remove(temporary);
            }
            catch (...)
            {
                std::error_code ignored;
                std::filesystem::remove(temporary, ignored);
                throw;
            }
        }

        std::ifstream input(path);
        std::string text;
        input.width(37);
        if (input >> text && (input >> std::ws).eof())
        {
            if (const auto id = AccountId::parse(text); id && id->bytes()[6] >> 4 == 4)
                return *id;
        }
        throw std::runtime_error("Cannot read multiplayer-account.id. Expected a valid account UUID.");
    }
}
