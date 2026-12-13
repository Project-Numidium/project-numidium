#include "serialization.hpp"

#include <components/misc/endianness.hpp>

#include <cmath>
#include <cstring>
#include <stdexcept>
#include <utility>

namespace Persistence
{
    namespace
    {
        // This version describes the encoding, independent of the world and namespace schemas.
        constexpr std::uint8_t encodingVersion = 1;
        constexpr std::size_t maxDepth = 32;
        constexpr std::size_t maxNodes = 65536;

        enum class Tag : std::uint8_t
        {
            Null = 0,
            False = 1,
            True = 2,
            Integer = 3,
            Number = 4,
            String = 5,
            Array = 6,
            Map = 7
        };

        struct Limits
        {
            std::size_t mNodes = 0;

            void visit(std::size_t depth)
            {
                if (depth > maxDepth || ++mNodes > maxNodes)
                    throw std::length_error("Persistent value exceeds nesting or element limit");
            }
        };

        void checkNumber(double number)
        {
            if (!std::isfinite(number))
                throw std::invalid_argument("Persistent numbers must be finite");
        }

        class Encoder
        {
        public:
            std::vector<std::byte> encode(const Value& value)
            {
                append(encodingVersion);
                write(value, 0);
                return std::move(mBytes);
            }

        private:
            void appendBytes(std::span<const std::byte> bytes)
            {
                if (bytes.size() > maxValueBytes - mBytes.size())
                    throw std::length_error("Persistent value is too large");
                mBytes.insert(mBytes.end(), bytes.begin(), bytes.end());
            }

            void append(auto number)
            {
                const auto encoded = Misc::toLittleEndian(number);
                appendBytes(std::as_bytes(std::span(&encoded, 1)));
            }

            void tag(Tag type) { append(static_cast<std::uint8_t>(type)); }

            void writeString(const std::string& text)
            {
                append(static_cast<std::uint32_t>(text.size()));
                appendBytes(std::as_bytes(std::span(text)));
            }

            void write(const Value& value, std::size_t depth)
            {
                mLimits.visit(depth);
                const auto& data = value.mData;
                if (std::holds_alternative<std::monostate>(data))
                    tag(Tag::Null);
                else if (const auto* boolean = std::get_if<bool>(&data))
                    tag(*boolean ? Tag::True : Tag::False);
                else if (const auto* integer = std::get_if<std::int64_t>(&data))
                {
                    tag(Tag::Integer);
                    append(*integer);
                }
                else if (const auto* number = std::get_if<double>(&data))
                {
                    checkNumber(*number);
                    tag(Tag::Number);
                    append(*number);
                }
                else if (const auto* text = std::get_if<std::string>(&data))
                {
                    tag(Tag::String);
                    writeString(*text);
                }
                else if (const auto* array = std::get_if<Value::Array>(&data))
                {
                    tag(Tag::Array);
                    append(static_cast<std::uint32_t>(array->size()));
                    for (const auto& child : *array)
                        write(child, depth + 1);
                }
                else
                {
                    const auto& map = std::get<Value::Map>(data);
                    tag(Tag::Map);
                    append(static_cast<std::uint32_t>(map.size()));
                    for (const auto& [key, child] : map)
                    {
                        writeString(key);
                        write(child, depth + 1);
                    }
                }
            }

            Limits mLimits;
            std::vector<std::byte> mBytes;
        };

        class Decoder
        {
        public:
            Value decode(std::span<const std::byte> bytes)
            {
                if (bytes.size() > maxValueBytes)
                    throw std::length_error("Persistent value is too large");
                mBytes = bytes;
                if (read<std::uint8_t>() != encodingVersion)
                    throw std::runtime_error("Unsupported persistent value encoding");
                Value value = readValue(0);
                if (!mBytes.empty())
                    throw std::runtime_error("Trailing bytes in persistent value");
                return value;
            }

        private:
            std::span<const std::byte> take(std::size_t count)
            {
                if (count > mBytes.size())
                    throw std::runtime_error("Truncated persistent value");
                const auto result = mBytes.first(count);
                mBytes = mBytes.subspan(count);
                return result;
            }

            template <class T>
            T read()
            {
                T number;
                std::memcpy(&number, take(sizeof(T)).data(), sizeof(T));
                return Misc::fromLittleEndian(number);
            }

            std::string readString()
            {
                const auto bytes = take(read<std::uint32_t>());
                return { reinterpret_cast<const char*>(bytes.data()), bytes.size() };
            }

            Value readValue(std::size_t depth)
            {
                mLimits.visit(depth);
                switch (static_cast<Tag>(read<std::uint8_t>()))
                {
                    case Tag::Null:
                        return {};
                    case Tag::False:
                        return { false };
                    case Tag::True:
                        return { true };
                    case Tag::Integer:
                        return { read<std::int64_t>() };
                    case Tag::Number:
                    {
                        const auto number = read<double>();
                        checkNumber(number);
                        return { number };
                    }
                    case Tag::String:
                        return { readString() };
                    case Tag::Array:
                    {
                        Value::Array array;
                        for (auto count = read<std::uint32_t>(); count > 0; --count)
                            array.push_back(readValue(depth + 1));
                        return { std::move(array) };
                    }
                    case Tag::Map:
                    {
                        Value::Map map;
                        for (auto count = read<std::uint32_t>(); count > 0; --count)
                        {
                            auto key = readString();
                            if (!map.emplace(std::move(key), readValue(depth + 1)).second)
                                throw std::runtime_error("Duplicate persistent map key");
                        }
                        return { std::move(map) };
                    }
                }
                throw std::runtime_error("Unknown persistent value tag");
            }

            Limits mLimits;
            std::span<const std::byte> mBytes;
        };
    }

    std::vector<std::byte> serialize(const Value& value)
    {
        return Encoder().encode(value);
    }

    Value deserialize(std::span<const std::byte> bytes)
    {
        return Decoder().decode(bytes);
    }
}
