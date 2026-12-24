#include "inventoryprotocol.hpp"
#include "worldpacket.hpp"

namespace Network
{
    std::vector<std::uint8_t> makeInventoryRequest(const LuaV2::InventoryRequest& request)
    {
        Packet::Writer out(MessageType::InventoryRequest);
        out.integer(request.mSequence);
        out.integer(static_cast<std::uint8_t>(request.mAction));
        out.text(request.mTarget);
        out.text(request.mDestination);
        out.text(request.mSlot);
        out.integer(request.mCount);
        out.integer(request.mRevision);
        out.integer(request.mDestinationRevision);
        out.integer(request.mFocus.mMovement);
        out.integer(static_cast<std::uint8_t>(request.mFocus.mHit.has_value()));
        if (request.mFocus.mHit)
            out.point(*request.mFocus.mHit);
        return std::move(out.mBytes);
    }

    std::optional<LuaV2::InventoryRequest> readInventoryRequest(std::span<const std::uint8_t> bytes)
    {
        if (!isPacket(bytes, MessageType::InventoryRequest, bytes.size()))
            return {};
        try
        {
            Packet::Reader in{ bytes.subspan(headerSize) };
            LuaV2::InventoryRequest request;
            request.mSequence = in.integer<std::uint32_t>();
            request.mAction = static_cast<LuaV2::InventoryAction>(in.integer<std::uint8_t>());
            request.mTarget = in.text(128);
            request.mDestination = in.text(128);
            request.mSlot = in.text(64);
            request.mCount = in.integer<std::uint32_t>();
            request.mRevision = in.integer<std::uint32_t>();
            request.mDestinationRevision = in.integer<std::uint32_t>();
            request.mFocus.mMovement = in.integer<std::uint32_t>();
            if (in.flag())
                request.mFocus.mHit = in.point();
            if (!in.mBytes.empty() || request.mAction >= LuaV2::InventoryAction::Create || !request.mCount
                || !request.mSequence)
                return {};
            return request;
        }
        catch (const Packet::InvalidPacket&)
        {
            return {};
        }
    }

    std::vector<std::uint8_t> makeInventoryTransaction(const LuaV2::InventoryTransaction& event, bool own)
    {
        Packet::Writer out(MessageType::InventoryTransaction);
        out.text(event.mActor);
        out.integer(static_cast<std::uint8_t>(event.mAction));
        out.integer(own ? event.mSequence : std::uint32_t{ 0 });
        out.point(event.mPosition);
        out.integer(static_cast<std::uint8_t>(event.mAcquired));
        out.integer(static_cast<std::uint32_t>(event.mItems.size()));
        for (const auto& item : event.mItems)
        {
            out.text(item.mRecord);
            out.integer(item.mCount);
            out.text(own ? std::string_view(item.mItem) : std::string_view{});
        }
        return std::move(out.mBytes);
    }

    std::optional<LuaV2::InventoryTransaction> readInventoryTransaction(std::span<const std::uint8_t> bytes)
    {
        if (!isPacket(bytes, MessageType::InventoryTransaction, bytes.size()))
            return {};
        try
        {
            Packet::Reader in{ bytes.subspan(headerSize) };
            LuaV2::InventoryTransaction event;
            event.mActor = in.text(128);
            event.mAction = static_cast<LuaV2::InventoryAction>(in.integer<std::uint8_t>());
            event.mSequence = in.integer<std::uint32_t>();
            event.mPosition = in.point();
            event.mAcquired = in.flag();
            const auto size = in.integer<std::uint32_t>();
            if (event.mActor.empty() || event.mAction < LuaV2::InventoryAction::Transfer
                || event.mAction > LuaV2::InventoryAction::Destroy || !size || size > in.mBytes.size() / 8)
                return {};
            for (std::uint32_t i = 0; i < size; ++i)
            {
                auto& item = event.mItems.emplace_back();
                item.mRecord = in.text();
                item.mCount = in.integer<std::uint32_t>();
                item.mItem = in.text(128);
                if (!item.mRecord.starts_with("record:") || !item.mCount || item.mCount > INT32_MAX)
                    return {};
            }
            if (!in.mBytes.empty())
                return {};
            return event;
        }
        catch (const Packet::InvalidPacket&)
        {
            return {};
        }
    }

    std::vector<std::uint8_t> makeInventoryResult(LuaV2::InventoryResult result)
    {
        Packet::Writer out(MessageType::InventoryResult);
        out.integer(result.mSequence);
        out.integer(static_cast<std::uint8_t>(result.mApplied));
        return std::move(out.mBytes);
    }

    std::optional<LuaV2::InventoryResult> readInventoryResult(std::span<const std::uint8_t> bytes)
    {
        if (!isPacket(bytes, MessageType::InventoryResult, headerSize + 5) || bytes.back() > 1)
            return {};
        return LuaV2::InventoryResult{ readUnsigned<std::uint32_t>(bytes.data() + headerSize), bytes.back() != 0 };
    }
}
