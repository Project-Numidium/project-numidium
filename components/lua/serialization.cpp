#include "serialization.hpp"

#include <cassert>
#include <cmath>
#include <cstring>
#include <type_traits>
#include <vector>

#include <components/misc/endianness.hpp>

#include "binding.hpp"
#include "readonly.hpp"
#include "sharedvalues.hpp"

namespace LuaUtil
{

    constexpr unsigned char FORMAT_VERSION = 0;
    constexpr int MAX_WRITE_DEPTH = 32;

    enum class SerializedType : char
    {
        NUMBER = 0x0,
        LONG_STRING = 0x1,
        BOOLEAN = 0x2,
        TABLE_START = 0x3,
        TABLE_END = 0x4,

        VEC2 = 0x10,
        VEC3 = 0x11,
        TRANSFORM_M = 0x12,
        TRANSFORM_Q = 0x13,
        VEC4 = 0x14,
        COLOR = 0x15,

        // All values should be lesser than 0x20 (SHORT_STRING_FLAG).
    };
    constexpr unsigned char SHORT_STRING_FLAG = 0x20; // 0b001SSSSS. SSSSS = string length
    constexpr unsigned char CUSTOM_FULL_FLAG = 0x40; // 0b01TTTTTT + 32bit dataSize
    constexpr unsigned char CUSTOM_COMPACT_FLAG = 0x80; // 0b1SSSSTTT. SSSS = dataSize, TTT = (typeName size - 1)

    static void appendType(BinaryData& out, SerializedType type)
    {
        out.push_back(static_cast<char>(type));
    }

    template <typename T>
    static void appendValue(BinaryData& out, T v)
    {
        v = Misc::toLittleEndian(v);
        out.append(reinterpret_cast<const char*>(&v), sizeof(v));
    }

    static std::string_view take(std::string_view& binaryData, size_t size)
    {
        if (size > binaryData.size())
            throw std::runtime_error("Unexpected end of serialized data.");
        const auto result = binaryData.substr(0, size);
        binaryData.remove_prefix(size);
        return result;
    }

    template <typename T>
    static T getValue(std::string_view& binaryData)
    {
        T v;
        std::memcpy(&v, take(binaryData, sizeof(T)).data(), sizeof(T));
        return Misc::fromLittleEndian(v);
    }

    static void appendString(BinaryData& out, std::string_view str)
    {
        if (str.size() < 32)
            out.push_back(SHORT_STRING_FLAG | char(str.size()));
        else
        {
            appendType(out, SerializedType::LONG_STRING);
            appendValue<uint32_t>(out, static_cast<uint32_t>(str.size()));
        }
        out.append(str.data(), str.size());
    }

    static void appendData(BinaryData& out, const void* data, size_t dataSize)
    {
        out.append(reinterpret_cast<const char*>(data), dataSize);
    }

    void UserdataSerializer::append(BinaryData& out, std::string_view typeName, const void* data, size_t dataSize)
    {
        assert(!typeName.empty() && typeName.size() <= 64);
        if (typeName.size() <= 8 && dataSize < 16)
        { // Compact form: 0b1SSSSTTT. SSSS = dataSize, TTT = (typeName size - 1).
            auto t = static_cast<unsigned char>(CUSTOM_COMPACT_FLAG | (dataSize << 3) | (typeName.size() - 1));
            out.push_back(t);
        }
        else
        { // Full form: 0b01TTTTTT + 32bit dataSize.
            auto t = static_cast<unsigned char>(CUSTOM_FULL_FLAG | (typeName.size() - 1));
            out.push_back(t);
            appendValue<uint32_t>(out, static_cast<uint32_t>(dataSize));
        }
        out.append(typeName.data(), typeName.size());
        appendData(out, data, dataSize);
    }

    void UserdataSerializer::appendRefNum(BinaryData& out, ESM::RefNum refnum)
    {
        static_assert(sizeof(ESM::RefNum) == 8);
        refnum.mIndex = Misc::toLittleEndian(refnum.mIndex);
        refnum.mContentFile = Misc::toLittleEndian(refnum.mContentFile);
        append(out, sRefNumTypeName, &refnum, sizeof(ESM::RefNum));
    }

    bool BasicSerializer::serialize(BinaryData& out, lua_State* lua, int index) const
    {
        appendRefNum(out, readRefNumValue(lua, index));
        return true;
    }

    bool BasicSerializer::deserialize(std::string_view typeName, std::string_view binaryData, lua_State* lua) const
    {
        if (typeName != sRefNumTypeName)
            return false;
        ESM::RefNum refnum = loadRefNum(binaryData);
        if (mAdjustContentFilesIndexFn)
            refnum.mContentFile = mAdjustContentFilesIndexFn(refnum.mContentFile);
        pushRefNumValue(lua, refnum);
        return true;
    }

    ESM::RefNum UserdataSerializer::loadRefNum(std::string_view data)
    {
        if (data.size() != sizeof(ESM::RefNum))
            throw std::runtime_error("Incorrect serialization format. Size of RefNum doesn't match.");
        ESM::RefNum refnum;
        std::memcpy(&refnum, data.data(), sizeof(ESM::RefNum));
        refnum.mIndex = Misc::fromLittleEndian(refnum.mIndex);
        refnum.mContentFile = Misc::fromLittleEndian(refnum.mContentFile);
        return refnum;
    }

    static void serializeUserdata(
        BinaryData& out, lua_State* lua, int index, const UserdataSerializer* customSerializer)
    {
        // Wire format is byte-identical to the pre-glm version. The former matrix type and glm::mat4
        // share the same 16-float memory image (osg row-major storage of a row-vector
        // transformation lands at the same positions as glm column-major storage of the
        // equivalent column-vector transformation), so writing glm's memory positions
        // 0..15 produces the same bytes the previous osg impl wrote. Same story for the
        // quat's four floats.
        if (const auto value = readSharedValue(lua, index))
        {
            std::visit(
                [&out](const auto& v) {
                    using T = std::decay_t<decltype(v)>;
                    if constexpr (std::is_same_v<T, TransformM>)
                    {
                        appendType(out, SerializedType::TRANSFORM_M);
                        for (int i = 0; i < 4; ++i)
                            for (int j = 0; j < 4; ++j)
                                appendValue<double>(out, v.mM[i][j]);
                    }
                    else if constexpr (std::is_same_v<T, TransformQ>)
                    {
                        appendType(out, SerializedType::TRANSFORM_Q);
                        appendValue<double>(out, v.mQ.x);
                        appendValue<double>(out, v.mQ.y);
                        appendValue<double>(out, v.mQ.z);
                        appendValue<double>(out, v.mQ.w);
                    }
                    else if constexpr (std::is_same_v<T, Misc::Color>)
                    {
                        appendType(out, SerializedType::COLOR);
                        appendValue<float>(out, v.r());
                        appendValue<float>(out, v.g());
                        appendValue<float>(out, v.b());
                        appendValue<float>(out, v.a());
                    }
                    else
                    {
                        if constexpr (std::is_same_v<T, Vec2>)
                            appendType(out, SerializedType::VEC2);
                        else if constexpr (std::is_same_v<T, Vec3>)
                            appendType(out, SerializedType::VEC3);
                        else
                            appendType(out, SerializedType::VEC4);
                        for (int i = 0; i < v.length(); ++i)
                            appendValue<double>(out, v[i]);
                    }
                },
                *value);
            return;
        }
        if (customSerializer && customSerializer->serialize(out, lua, index))
            return;
        throw std::runtime_error("Value is not serializable.");
    }

    static void serializeValue(
        BinaryData& out, lua_State* lua, int index, const UserdataSerializer* customSerializer, int depth)
    {
        if (!lua_checkstack(lua, 3))
            throw std::runtime_error("not enough Lua stack space to serialize a value");
        switch (lua_type(lua, index))
        {
            case LUA_TLIGHTUSERDATA:
                throw std::runtime_error("Light userdata is not allowed to be serialized.");
            case LUA_TFUNCTION:
                throw std::runtime_error("Functions are not allowed to be serialized.");
            case LUA_TUSERDATA:
                serializeUserdata(out, lua, index, customSerializer);
                return;
            case LUA_TTABLE:
            {
                if (depth >= MAX_WRITE_DEPTH)
                    throw std::runtime_error(
                        "Can not serialize more than 32 nested tables. Likely the table contains itself.");
                appendType(out, SerializedType::TABLE_START);
                lua_pushnil(lua);
                while (lua_next(lua, index))
                {
                    const int top = lua_gettop(lua);
                    serializeValue(out, lua, top - 1, customSerializer, depth + 1);
                    serializeValue(out, lua, top, customSerializer, depth + 1);
                    lua_pop(lua, 1);
                }
                appendType(out, SerializedType::TABLE_END);
                return;
            }
            case LUA_TNUMBER:
                appendType(out, SerializedType::NUMBER);
                appendValue<double>(out, lua_tonumber(lua, index));
                return;
            case LUA_TSTRING:
            {
                size_t size = 0;
                const char* data = lua_tolstring(lua, index, &size);
                appendString(out, { data, size });
                return;
            }
            case LUA_TBOOLEAN:
                appendType(out, SerializedType::BOOLEAN);
                out.push_back(lua_toboolean(lua, index) ? 1 : 0);
                return;
            default:
                throw std::runtime_error("Unknown Lua type.");
        }
    }

    // Return true when the pushed value is a table whose entries still need to be read.
    static bool pushValue(lua_State* lua, std::string_view& binaryData, const UserdataSerializer* customSerializer)
    {
        if (!lua_checkstack(lua, 3))
            throw std::runtime_error("not enough Lua stack space to deserialize a value");
        const unsigned char type = getValue<unsigned char>(binaryData);
        if (type & (CUSTOM_COMPACT_FLAG | CUSTOM_FULL_FLAG))
        {
            size_t typeNameSize, dataSize;
            if (type & CUSTOM_COMPACT_FLAG)
            { // Compact form: 0b1SSSSTTT. SSSS = dataSize, TTT = (typeName size - 1).
                typeNameSize = (type & 7) + 1;
                dataSize = (type >> 3) & 15;
            }
            else
            { // Full form: 0b01TTTTTT + 32bit dataSize.
                typeNameSize = (type & 63) + 1;
                dataSize = getValue<uint32_t>(binaryData);
            }
            const auto typeName = take(binaryData, typeNameSize);
            const auto data = take(binaryData, dataSize);
            if (!customSerializer || !customSerializer->deserialize(typeName, data, lua))
                throw std::runtime_error("Unknown type in serialized data: " + std::string(typeName));
            return false;
        }
        if (type & SHORT_STRING_FLAG)
        {
            size_t size = type & 0x1f;
            Binding::pushString(lua, take(binaryData, size));
            return false;
        }
        switch (static_cast<SerializedType>(type))
        {
            case SerializedType::NUMBER:
                lua_pushnumber(lua, getValue<double>(binaryData));
                return false;
            case SerializedType::BOOLEAN:
                lua_pushboolean(lua, getValue<char>(binaryData) != 0);
                return false;
            case SerializedType::LONG_STRING:
            {
                uint32_t size = getValue<uint32_t>(binaryData);
                Binding::pushString(lua, take(binaryData, size));
                return false;
            }
            case SerializedType::TABLE_START:
                lua_newtable(lua);
                return true;
            case SerializedType::TABLE_END:
                throw std::runtime_error("Unexpected end of table during deserialization.");
            case SerializedType::VEC2:
            {
                float x = static_cast<float>(getValue<double>(binaryData));
                float y = static_cast<float>(getValue<double>(binaryData));
                pushSharedValue(lua, Vec2(x, y));
                return false;
            }
            case SerializedType::VEC3:
            {
                float x = static_cast<float>(getValue<double>(binaryData));
                float y = static_cast<float>(getValue<double>(binaryData));
                float z = static_cast<float>(getValue<double>(binaryData));
                pushSharedValue(lua, Vec3(x, y, z));
                return false;
            }
            case SerializedType::TRANSFORM_M:
            {
                glm::mat4 mat;
                for (int i = 0; i < 4; i++)
                    for (int j = 0; j < 4; j++)
                        mat[i][j] = static_cast<float>(getValue<double>(binaryData));
                pushSharedValue(lua, asTransform(mat));
                return false;
            }
            case SerializedType::TRANSFORM_Q:
            {
                const float x = static_cast<float>(getValue<double>(binaryData));
                const float y = static_cast<float>(getValue<double>(binaryData));
                const float z = static_cast<float>(getValue<double>(binaryData));
                const float w = static_cast<float>(getValue<double>(binaryData));
                pushSharedValue(lua, asTransform(glm::quat(w, x, y, z)));
                return false;
            }
            case SerializedType::VEC4:
            {
                float x = static_cast<float>(getValue<double>(binaryData));
                float y = static_cast<float>(getValue<double>(binaryData));
                float z = static_cast<float>(getValue<double>(binaryData));
                float w = static_cast<float>(getValue<double>(binaryData));
                pushSharedValue(lua, Vec4(x, y, z, w));
                return false;
            }
            case SerializedType::COLOR:
            {
                float r = getValue<float>(binaryData);
                float g = getValue<float>(binaryData);
                float b = getValue<float>(binaryData);
                float a = getValue<float>(binaryData);
                pushSharedValue(lua, Misc::Color(r, g, b, a));
                return false;
            }
        }
        throw std::runtime_error("Unknown type in serialized data: " + std::to_string(type));
    }

    BinaryData serialize(lua_State* lua, int index, const UserdataSerializer* customSerializer)
    {
        if (lua_isnoneornil(lua, index))
            return {};
        const int top = lua_gettop(lua);
        if (index < 0 && index > LUA_REGISTRYINDEX)
            index += top + 1;
        BinaryData result(1, FORMAT_VERSION);
        try
        {
            serializeValue(result, lua, index, customSerializer, 0);
        }
        catch (const std::runtime_error&)
        {
            lua_settop(lua, top);
            throw;
        }
        return result;
    }

    void pushDeserialized(
        lua_State* lua, std::string_view binaryData, const UserdataSerializer* customSerializer, bool readOnly)
    {
        if (binaryData.empty())
        {
            if (!lua_checkstack(lua, 1))
                throw std::runtime_error("not enough Lua stack space to deserialize a value");
            lua_pushnil(lua);
            return;
        }
        if (binaryData[0] != FORMAT_VERSION)
            throw std::runtime_error("Incorrect version of Lua serialization format: "
                + std::to_string(static_cast<unsigned>(binaryData[0])));
        binaryData.remove_prefix(1);
        const int top = lua_gettop(lua);
        try
        {
            enum class Next
            {
                Key,
                Value
            };
            std::vector<Next> tables;
            if (pushValue(lua, binaryData, customSerializer))
                tables.push_back(Next::Key);

            while (!tables.empty())
            {
                if (binaryData.empty())
                    throw std::runtime_error("Unexpected end of serialized data.");
                if (binaryData.front() == char(SerializedType::TABLE_END))
                {
                    if (tables.back() != Next::Key)
                        throw std::runtime_error("Unexpected end of table during deserialization.");
                    binaryData.remove_prefix(1);
                    if (readOnly)
                        wrapReadOnly(lua);
                    tables.pop_back();
                    if (tables.empty())
                        break;
                }
                else if (pushValue(lua, binaryData, customSerializer))
                {
                    tables.push_back(Next::Key);
                    continue;
                }

                if (tables.back() == Next::Key)
                    tables.back() = Next::Value;
                else
                {
                    if (lua_isnil(lua, -2) || (lua_type(lua, -2) == LUA_TNUMBER && std::isnan(lua_tonumber(lua, -2))))
                        throw std::runtime_error("Invalid table key in serialized data");
                    lua_rawset(lua, -3);
                    tables.back() = Next::Key;
                }
            }

            if (!binaryData.empty())
                throw std::runtime_error("Unexpected data after serialized object");
        }
        catch (const std::runtime_error&)
        {
            lua_settop(lua, top);
            throw;
        }
    }

}
