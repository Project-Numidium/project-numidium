#ifndef NUMIDIUM_NETWORK_SECURECHANNEL_H
#define NUMIDIUM_NETWORK_SECURECHANNEL_H

#include "identityprotocol.hpp"

#include <filesystem>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace Network
{
    struct SecurityError : std::runtime_error
    {
        using std::runtime_error::runtime_error;
    };

    // One ephemeral invitation for the lifetime of a public listener.
    class SecureChannel;
    class ListenerCredentials
    {
    public:
        ListenerCredentials();
        std::string inviteCode() const;

    private:
        friend class SecureChannel;
        struct Impl;
        std::shared_ptr<Impl> mImpl;
    };

    // The reliable GNS connection carries TLS records. Only verified application data reaches the game protocol.
    class SecureChannel
    {
    public:
        explicit SecureChannel(const ListenerCredentials& listener);
        SecureChannel(const std::filesystem::path& profile, std::string_view invite);
        ~SecureChannel();

        bool ready() const;
        void start();
        std::vector<std::uint8_t> receive(std::span<const std::uint8_t> packet);
        void write(std::span<const std::uint8_t> packet);
        std::vector<std::uint8_t> takeOutput();

        Hello clientHello(Hello hello) const;
        std::optional<AccountId> authenticate(std::span<const std::uint8_t> token) const;

    private:
        struct Impl;
        std::unique_ptr<Impl> mImpl;
    };
}

#endif
