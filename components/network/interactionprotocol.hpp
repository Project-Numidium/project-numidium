#pragma once

#include "character.hpp"
#include "worldpacket.hpp"

namespace Network
{
    inline auto makeChoice(const LuaV2::InteractionChoice& choice)
    {
        Packet::Writer out(MessageType::InteractionChoice);
        out.integer(choice.mRevision);
        out.integer(choice.mIndex);
        out.text(choice.mText);
        for (const auto& field : choice.mFields)
            out.text(field);
        return std::move(out.mBytes);
    }

    inline std::optional<LuaV2::InteractionChoice> readChoice(std::span<const std::uint8_t> bytes)
    {
        if (!isPacket(bytes, MessageType::InteractionChoice, bytes.size()))
            return {};
        try
        {
            Packet::Reader in{ bytes.subspan(headerSize) };
            LuaV2::InteractionChoice choice{ in.integer<std::uint32_t>(), in.integer<std::uint8_t>(), in.text(64) };
            if (choice.mIndex > 64 || (!choice.mText.empty() && !validCharacterName(choice.mText)))
                return {};
            while (!in.mBytes.empty())
            {
                if (choice.mFields.size() >= LuaV2::InteractionChoice::MaxFields || !choice.mText.empty())
                    return {};
                choice.mFields.push_back(in.text(LuaV2::InteractionChoice::MaxFieldBytes));
            }
            return choice;
        }
        catch (const Packet::InvalidPacket&)
        {
            return {};
        }
    }
}
