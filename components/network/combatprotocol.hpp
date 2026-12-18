#pragma once

#include "worldpacket.hpp"

namespace Network
{
    // The peer assignment supplies the actor. Costs, damage and hit timing never cross this boundary.
    inline std::vector<std::uint8_t> makeCombatRequest(const LuaV2::CombatRequest& request)
    {
        Packet::Writer out(MessageType::CombatRequest);
        out.integer(request.mSequence);
        out.integer(static_cast<std::uint8_t>(request.mAction));
        out.text(request.mTarget);
        out.text(request.mSource);
        return std::move(out.mBytes);
    }

    inline std::optional<LuaV2::CombatRequest> readCombatRequest(std::span<const std::uint8_t> bytes)
    {
        if (!isPacket(bytes, MessageType::CombatRequest, bytes.size()))
            return {};
        try
        {
            Packet::Reader in{ bytes.subspan(headerSize) };
            LuaV2::CombatRequest request;
            request.mSequence = in.integer<std::uint32_t>();
            request.mAction = static_cast<LuaV2::CombatAction>(in.integer<std::uint8_t>());
            request.mTarget = in.text(128);
            request.mSource = in.text(384);
            using Action = LuaV2::CombatAction;
            if (!in.mBytes.empty() || !request.mSequence)
                return {};
            switch (request.mAction)
            {
                case Action::BeginAttack:
                    if (!request.mTarget.empty() || request.mSource.size() > 32)
                        return {};
                    break;
                case Action::CancelAttack:
                    if (!request.mTarget.empty())
                        return {};
                    [[fallthrough]];
                case Action::ReleaseAttack:
                case Action::Attack:
                    if (!request.mSource.empty())
                        return {};
                    break;
                case Action::Cast:
                case Action::Enchantment:
                    if (request.mSource.empty() || request.mTarget.empty())
                        return {};
                    break;
                default:
                    return {};
            }
            return request;
        }
        catch (const Packet::InvalidPacket&)
        {
            return {};
        }
    }

    inline std::vector<std::uint8_t> makeSpellbook(const std::vector<std::string>& spells)
    {
        Packet::Writer out(MessageType::Spellbook);
        for (const auto& id : spells)
            out.text(id);
        return std::move(out.mBytes);
    }

    inline std::optional<std::vector<std::string>> readSpellbook(std::span<const std::uint8_t> bytes)
    {
        if (!isPacket(bytes, MessageType::Spellbook, bytes.size()))
            return {};
        try
        {
            Packet::Reader in{ bytes.subspan(headerSize) };
            std::vector<std::string> spells;
            while (!in.mBytes.empty())
                spells.push_back(in.text(384));
            return spells;
        }
        catch (const Packet::InvalidPacket&)
        {
            return {};
        }
    }
}
