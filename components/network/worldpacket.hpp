#pragma once
#include "worldprotocol.hpp"
#include <bit>
#include <cmath>
#include <stdexcept>
namespace Network
{
    namespace Packet
    {
        using namespace LuaV2;

        class Writer
        {
        public:
            explicit Writer(MessageType type)
            {
                const auto header = makePacket(type);
                mBytes.assign(header.begin(), header.end());
            }

            template <class T>
            void integer(T value)
            {
                const auto offset = mBytes.size();
                mBytes.resize(offset + sizeof(T));
                writeUnsigned(mBytes.data() + offset, value);
            }

            void text(std::string_view value)
            {
                if (value.size() > 2048)
                    throw std::length_error("World object field too long");
                integer(static_cast<std::uint16_t>(value.size()));
                mBytes.insert(mBytes.end(), value.begin(), value.end());
            }

            void point(Point value)
            {
                for (const float coordinate : { value.mX, value.mY, value.mZ })
                    integer(std::bit_cast<std::uint32_t>(coordinate));
            }

            void attribute(const Value& value)
            {
                integer(static_cast<std::uint8_t>(value.index()));
                if (const auto* flag = std::get_if<bool>(&value))
                    integer(static_cast<std::uint8_t>(*flag));
                else if (const auto* number = std::get_if<double>(&value))
                    integer(std::bit_cast<std::uint64_t>(*number));
                else
                    text(std::get<std::string>(value));
            }

            std::vector<std::uint8_t> mBytes;
        };

        struct InvalidPacket
        {
        };

        struct Reader
        {
            std::span<const std::uint8_t> mBytes;

            template <class T>
            T integer()
            {
                if (mBytes.size() < sizeof(T))
                    throw InvalidPacket{};
                const auto result = readUnsigned<T>(mBytes.data());
                mBytes = mBytes.subspan(sizeof(T));
                return result;
            }

            bool flag()
            {
                const auto value = integer<std::uint8_t>();
                if (value > 1)
                    throw InvalidPacket{};
                return value != 0;
            }

            std::string text(std::size_t limit = 2048)
            {
                const auto size = integer<std::uint16_t>();
                if (size > limit || size > mBytes.size())
                    throw InvalidPacket{};
                std::string result(reinterpret_cast<const char*>(mBytes.data()), size);
                mBytes = mBytes.subspan(size);
                return result;
            }

            Point point()
            {
                Point result;
                for (float* value : { &result.mX, &result.mY, &result.mZ })
                {
                    *value = std::bit_cast<float>(integer<std::uint32_t>());
                    if (!std::isfinite(*value))
                        throw InvalidPacket{};
                }
                return result;
            }

            Value attribute()
            {
                switch (integer<std::uint8_t>())
                {
                    case 0:
                        return flag();
                    case 1:
                    {
                        const auto number = std::bit_cast<double>(integer<std::uint64_t>());
                        if (!std::isfinite(number))
                            throw InvalidPacket{};
                        return number;
                    }
                    case 2:
                        return text(512);
                    default:
                        throw InvalidPacket{};
                }
            }
        };
    }

}
