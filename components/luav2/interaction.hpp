#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace LuaV2
{
    using Value = std::variant<bool, double, std::string>;
    using Attributes = std::map<std::string, Value, std::less<>>;

    class Runtime;
    class WorldBindings;

    struct Speech
    {
        std::uint32_t mRevision = 0;
        std::string mSpeaker;
        std::string mFile;
        std::string mText;
        bool operator==(const Speech&) const = default;
    };

    struct InteractionInput
    {
        int mIndex;
        std::string_view mText;
        std::span<const std::string> mFields;

        InteractionInput(int index, std::string_view text = {}, std::span<const std::string> fields = {})
            : mIndex(index), mText(text), mFields(fields)
        {
        }
    };

    // The actor and action are resolved by SERVER. Clients only choose a displayed option.
    struct Interaction
    {
        std::string mTarget;
        std::uint32_t mRevision = 0;
        std::string mText;
        std::vector<std::string> mOptions;
        std::string mSpeaker;
        // Private server data for the current page, sent only to the interacting player.
        Attributes mData;
        // Read-only stack references. A change of custody revokes the grant even before the page closes.
        struct Item
        {
            std::string mSource;
            std::int32_t mValue;
            bool operator==(const Item&) const = default;
        };
        static constexpr std::size_t MaxItems = 4096;
        std::map<std::string, Item, std::less<>> mItems;
        bool canClose() const
        {
            const auto it = mData.find("CanClose");
            return it == mData.end() || it->second != Value(false);
        }
        bool operator==(const Interaction&) const = default;
    };

    struct InteractionChoice
    {
        static constexpr std::size_t MaxFields = 16;
        static constexpr std::size_t MaxFieldBytes = 512;

        std::uint32_t mRevision;
        std::uint8_t mIndex; // Zero closes the current interaction.
        std::string mText;
        std::vector<std::string> mFields;
    };

    void registerInteractionService(Runtime& runtime, WorldBindings& view);
}
