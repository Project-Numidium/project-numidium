#include "utf8.hpp"

#include "binding.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <string>
#include <vector>

namespace
{
    constexpr std::string_view UTF8PATT = "[%z\x01-\x7F\xC2-\xF4][\x80-\xBF]*"; // %z is deprecated in Lua5.2
    constexpr uint32_t MAXUNICODE = 0x10FFFFu;

    std::int64_t getInteger(lua_State* lua, int index, std::string_view name)
    {
        const int type = lua_type(lua, index);
        if (type != LUA_TNUMBER)
            throw std::runtime_error(std::format(
                "bad argument #{} to '{}' (number expected, got {})", index, name, lua_typename(lua, type)));

        const double number = lua_tonumber(lua, index);
        constexpr double maxExclusive = 0x1p63;
        if (std::trunc(number) != number || number < -maxExclusive || number >= maxExclusive)
            throw std::runtime_error(
                std::format("bad argument #{} to '{}' (number has no integer representation)", index, name));

        return static_cast<std::int64_t>(number);
    }

    // If the input 'pos' is negative, it is treated as counting from the end of the string,
    // where -1 represents the last character position, -2 represents the second-to-last position,
    // and so on. If 'pos' is non-negative, it is used as-is.
    inline void relativePosition(int64_t& pos, const size_t len)
    {
        if (pos < 0)
            pos = std::max<int64_t>(0, pos + static_cast<int64_t>(len) + 1);
    }

    inline void codepointToUTF8(char32_t codepoint, std::string& str)
    {
        if (codepoint <= 0x7Fu)
        {
            str.push_back(static_cast<char>(codepoint));
        }
        else if (codepoint <= 0x7FFu)
        {
            str.push_back(static_cast<char>(0xC0 | ((codepoint & 0x7C0) >> 6)));
            str.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
        }
        else if (codepoint <= 0xFFFFu)
        {
            str.push_back(static_cast<char>(0xE0 | ((codepoint & 0xF000) >> 12)));
            str.push_back(static_cast<char>(0x80 | ((codepoint & 0xFC0) >> 6)));
            str.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
        }
        else if (codepoint <= MAXUNICODE)
        {
            str.push_back(static_cast<char>(0xF0 | ((codepoint & 0x1C0000) >> 18)));
            str.push_back(static_cast<char>(0x80 | ((codepoint & 0x3F000) >> 12)));
            str.push_back(static_cast<char>(0x80 | ((codepoint & 0xFC0) >> 6)));
            str.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
        }
        else
            throw std::runtime_error("Invalid codepoint");
    }

    // Advance the 1-based byte position on success.
    int64_t decodeNextUTF8Character(std::string_view s, int64_t& posByte)
    {
        const auto pos = static_cast<size_t>(posByte - 1);
        const unsigned char ch = static_cast<unsigned char>(s[pos]);
        int64_t codepoint = -1;
        size_t byteSize = 0;

        if ((ch & 0b10000000) == 0)
        {
            codepoint = ch;
            byteSize = 1;
        }
        else if ((ch & 0b11100000) == 0b11000000)
        {
            codepoint = ch & 0b00011111;
            byteSize = 2;
        }
        else if ((ch & 0b11110000) == 0b11100000)
        {
            codepoint = ch & 0b00001111;
            byteSize = 3;
        }
        else if ((ch & 0b11111000) == 0b11110000)
        {
            codepoint = ch & 0b00000111;
            byteSize = 4;
        }

        // construct codepoint for non-ascii
        for (size_t i = 1; i < byteSize; ++i)
        {
            // if not a continuation byte
            if ((pos + i) >= s.size() || (static_cast<unsigned char>(s[pos + i]) & 0b11000000) != 0b10000000)
            {
                return -1;
            }
            codepoint = (codepoint << 6) | (static_cast<unsigned char>(s[pos + i]) & 0b00111111);
        }

        posByte += byteSize;
        return codepoint;
    }

    int utf8Char(lua_State* lua)
    {
        std::string result;
        for (int i = 1; i <= lua_gettop(lua); ++i)
        {
            const int64_t codepoint = getInteger(lua, i, "char");
            if (codepoint < 0 || codepoint > MAXUNICODE)
                throw std::runtime_error(std::format("bad argument #{} to 'char' (value out of range)", i));
            codepointToUTF8(static_cast<char32_t>(codepoint), result);
        }
        LuaUtil::Binding::pushString(lua, result);
        return 1;
    }

    int nextCode(lua_State* lua)
    {
        const std::string_view s = LuaUtil::Binding::checkString(lua, lua_upvalueindex(1));
        auto next = static_cast<int64_t>(lua_tonumber(lua, lua_upvalueindex(2)));
        if (next > static_cast<int64_t>(s.size()))
        {
            lua_pushnil(lua);
            return 1;
        }
        const int64_t pos = next;
        const lua_Number index = lua_tonumber(lua, lua_upvalueindex(3));
        const int64_t codepoint = decodeNextUTF8Character(s, next);
        if (codepoint == -1)
            throw std::runtime_error(std::format("Invalid UTF-8 code at position {}", static_cast<int64_t>(index)));

        lua_pushnumber(lua, static_cast<lua_Number>(next));
        lua_replace(lua, lua_upvalueindex(2));
        lua_pushnumber(lua, index + 1);
        lua_replace(lua, lua_upvalueindex(3));
        lua_pushnumber(lua, static_cast<lua_Number>(pos));
        lua_pushnumber(lua, static_cast<lua_Number>(codepoint));
        return 2;
    }

    int utf8Codes(lua_State* lua)
    {
        LuaUtil::Binding::checkString(lua, 1);
        // Keep the original Lua string alive for as long as the iterator is reachable.
        lua_pushvalue(lua, 1);
        lua_pushnumber(lua, 1);
        lua_pushnumber(lua, 1);
        LuaUtil::Binding::pushFunction<nextCode>(lua, 3);
        return 1;
    }

    int utf8Len(lua_State* lua)
    {
        const std::string_view s = LuaUtil::Binding::checkString(lua, 1);
        int64_t first = lua_isnoneornil(lua, 2) ? 1 : getInteger(lua, 2, "len");
        int64_t last = lua_isnoneornil(lua, 3) ? -1 : getInteger(lua, 3, "len");
        relativePosition(first, s.size());
        relativePosition(last, s.size());
        if (first <= 0)
            throw std::runtime_error("bad argument #2 to 'len' (initial position out of bounds)");
        if (last > static_cast<int64_t>(s.size()))
            throw std::runtime_error("bad argument #3 to 'len' (final position out of bounds)");

        int64_t count = 0;
        for (int64_t pos = first; pos <= last; ++count)
        {
            if (decodeNextUTF8Character(s, pos) == -1)
            {
                lua_pushnil(lua);
                lua_pushnumber(lua, static_cast<lua_Number>(pos));
                return 2;
            }
        }
        lua_pushnumber(lua, static_cast<lua_Number>(count));
        return 1;
    }

    int utf8Codepoint(lua_State* lua)
    {
        const std::string_view s = LuaUtil::Binding::checkString(lua, 1);
        int64_t first = lua_isnoneornil(lua, 2) ? 1 : getInteger(lua, 2, "codepoint");
        int64_t last = lua_isnoneornil(lua, 3) ? first : getInteger(lua, 3, "codepoint");
        relativePosition(first, s.size());
        relativePosition(last, s.size());
        if (first <= 0)
            throw std::runtime_error("bad argument #2 to 'codepoint' (initial position out of bounds)");
        if (last > static_cast<int64_t>(s.size()))
            throw std::runtime_error("bad argument #3 to 'codepoint' (final position out of bounds)");

        int count = 0;
        for (int64_t pos = first; pos <= last; ++count)
        {
            const int64_t codepoint = decodeNextUTF8Character(s, pos);
            if (codepoint == -1)
                throw std::runtime_error(std::format("Invalid UTF-8 code at position {}", count + 1));
            if (!lua_checkstack(lua, 1))
                throw std::runtime_error("too many UTF-8 codepoints to return");
            lua_pushnumber(lua, static_cast<lua_Number>(codepoint));
        }
        return count;
    }

    int utf8Offset(lua_State* lua)
    {
        const std::string_view s = LuaUtil::Binding::checkString(lua, 1);
        const int64_t n = getInteger(lua, 2, "offset");
        const auto len = static_cast<int64_t>(s.size());
        int64_t first = n >= 0 ? 1 : len + 1;
        if (!lua_isnoneornil(lua, 3))
            first = getInteger(lua, 3, "offset");
        relativePosition(first, s.size());
        if (first < 1 || first > len + 1)
            throw std::runtime_error("bad argument #3 to 'offset' (position out of bounds)");

        std::vector<int64_t> positions{ 1 };
        for (int64_t pos = 1; pos <= len;)
        {
            if (decodeNextUTF8Character(s, pos) == -1)
                throw std::runtime_error(std::format("Invalid UTF-8 code at position {}", positions.size()));
            positions.push_back(pos);
        }

        const auto it = std::lower_bound(positions.begin(), positions.end(), first);
        if (*it != first)
        {
            if (n != 0)
                throw std::runtime_error("initial position is a continuation byte");
            lua_pushnumber(lua, static_cast<lua_Number>(*(it - 1)));
            return 1;
        }

        const int64_t delta = n > 0 ? n - 1 : n;
        if (delta < positions.begin() - it || delta >= positions.end() - it)
            lua_pushnil(lua);
        else
            lua_pushnumber(lua, static_cast<lua_Number>(*(it + delta)));
        return 1;
    }
}

namespace LuaUtf8
{
    void pushPackage(lua_State* lua)
    {
        lua_createtable(lua, 0, 6);
        LuaUtil::Binding::pushString(lua, UTF8PATT);
        lua_setfield(lua, -2, "charpattern");
        LuaUtil::Binding::setFunction<utf8Char>(lua, "char");
        LuaUtil::Binding::setFunction<utf8Codes>(lua, "codes");
        LuaUtil::Binding::setFunction<utf8Len>(lua, "len");
        LuaUtil::Binding::setFunction<utf8Codepoint>(lua, "codepoint");
        LuaUtil::Binding::setFunction<utf8Offset>(lua, "offset");
    }
}
