#ifndef NUMIDIUM_COMPONENTS_PERSISTENCE_SERIALIZATION_H
#define NUMIDIUM_COMPONENTS_PERSISTENCE_SERIALIZATION_H

#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <variant>
#include <vector>

namespace Persistence
{
    // A stored null is distinct from an absent key. Strings preserve arbitrary bytes.
    struct Value
    {
        using Array = std::vector<Value>;
        using Map = std::map<std::string, Value>;
        std::variant<std::monostate, bool, std::int64_t, double, std::string, Array, Map> mData;

        bool operator==(const Value&) const = default;
    };

    constexpr std::size_t maxValueBytes = 1024 * 1024;
    std::vector<std::byte> serialize(const Value& value);
    Value deserialize(std::span<const std::byte> bytes);
}

#endif
