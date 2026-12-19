#ifndef NUMIDIUM_NETWORK_IDENTITYPROTOCOL_H
#define NUMIDIUM_NETWORK_IDENTITYPROTOCOL_H

#include "actor.hpp"
#include "identity.hpp"
#include "protocol.hpp"

namespace Network
{
    constexpr std::size_t uuidSize = AccountId::Bytes{}.size();
    constexpr std::size_t accountOffset = headerSize + ContentFingerprint{}.size();
    using Hello = std::array<std::uint8_t, accountOffset + uuidSize>;

    inline Hello makeHello(ContentFingerprint fingerprint, std::optional<AccountId> account)
    {
        auto packet = makePacket<Hello{}.size()>(MessageType::Hello);
        std::ranges::copy(fingerprint, packet.begin() + headerSize);
        // Remote clients fill this field with the admission token after the TLS handshake.
        if (account)
            std::ranges::copy(account->bytes(), packet.begin() + accountOffset);
        return packet;
    }

    inline bool matchesContent(std::span<const std::uint8_t> hello, const ContentFingerprint& expected)
    {
        return hello.size() == Hello{}.size()
            && std::ranges::equal(hello.subspan(headerSize, expected.size()), expected);
    }

    // Private admission response. Other players only see the runtime actor ID.
    struct PlayerAssignment
    {
        WorldId mWorld;
        CharacterId mCharacter;
        ActorId mActor;
    };

    constexpr std::size_t assignmentSize = headerSize + 2 * uuidSize + sizeof(ActorId);

    inline auto makePlayerAssignment(const PlayerAssignment& assignment)
    {
        auto packet = makePacket<assignmentSize>(MessageType::PlayerAssigned);
        auto output = std::ranges::copy(assignment.mWorld.bytes(), packet.begin() + headerSize).out;
        std::ranges::copy(assignment.mCharacter.bytes(), output);
        writeUnsigned(packet.data() + headerSize + 2 * uuidSize, assignment.mActor);
        return packet;
    }

    inline std::optional<PlayerAssignment> readPlayerAssignment(std::span<const std::uint8_t> bytes)
    {
        if (!isPacket(bytes, MessageType::PlayerAssigned, assignmentSize))
            return {};
        const auto world = WorldId::fromBytes(bytes.subspan(headerSize, uuidSize));
        const auto character = CharacterId::fromBytes(bytes.subspan(headerSize + uuidSize, uuidSize));
        const auto actor = readUnsigned<ActorId>(bytes.data() + headerSize + 2 * uuidSize);
        if (!world || !character || actor == 0)
            return {};
        return PlayerAssignment{ *world, *character, actor };
    }
}

#endif
