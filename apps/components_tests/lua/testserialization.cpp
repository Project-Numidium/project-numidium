#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <glm/gtc/quaternion.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <components/lua/luastate.hpp>
#include <components/lua/serialization.hpp>
#include <components/lua/sharedvalues.hpp>

#include <components/misc/color.hpp>
#include <components/misc/endianness.hpp>

#include <components/testing/expecterror.hpp>
#include <components/testing/luatestutil.hpp>

namespace
{
    using namespace testing;

    TEST(LuaSerializationTest, Nil)
    {
        LuaUtil::LuaState vm(nullptr, nullptr);
        auto* lua = vm.unsafeState();
        lua_pushnil(lua);
        EXPECT_EQ(LuaUtil::serialize(lua, -1), "");
        LuaUtil::pushDeserialized(lua, "");
        EXPECT_TRUE(lua_isnil(lua, -1));
    }

    TEST(LuaSerializationTest, Number)
    {
        LuaUtil::LuaState vm(nullptr, nullptr);
        auto* lua = vm.unsafeState();
        lua_pushnumber(lua, 3.14);
        std::string serialized = LuaUtil::serialize(lua, -1);
        lua_pop(lua, 1);
        EXPECT_EQ(serialized.size(), 10); // version, type, 8 bytes value
        LuaUtil::pushDeserialized(lua, serialized);
        ASSERT_TRUE(lua_type(lua, -1) == LUA_TNUMBER);
        EXPECT_DOUBLE_EQ(lua_tonumber(lua, -1), 3.14);
    }

    TEST(LuaSerializationTest, Boolean)
    {
        LuaUtil::LuaState vm(nullptr, nullptr);
        auto* lua = vm.unsafeState();
        {
            lua_pushboolean(lua, true);
            std::string serialized = LuaUtil::serialize(lua, -1);
            lua_pop(lua, 1);
            EXPECT_EQ(serialized.size(), 3); // version, type, 1 byte value
            LuaUtil::pushDeserialized(lua, serialized);
            EXPECT_FALSE(lua_type(lua, -1) == LUA_TNUMBER);
            ASSERT_TRUE(lua_isboolean(lua, -1));
            EXPECT_TRUE(lua_toboolean(lua, -1));
        }
        {
            lua_pushboolean(lua, false);
            std::string serialized = LuaUtil::serialize(lua, -1);
            lua_pop(lua, 1);
            EXPECT_EQ(serialized.size(), 3); // version, type, 1 byte value
            LuaUtil::pushDeserialized(lua, serialized);
            EXPECT_FALSE(lua_type(lua, -1) == LUA_TNUMBER);
            ASSERT_TRUE(lua_isboolean(lua, -1));
            EXPECT_FALSE(lua_toboolean(lua, -1));
        }
    }

    TEST(LuaSerializationTest, String)
    {
        LuaUtil::LuaState vm(nullptr, nullptr);
        auto* lua = vm.unsafeState();
        std::string_view emptyString = "";
        std::string_view shortString = "abc";
        std::string_view longString = "It is a string with more than 32 characters...........................";

        {
            LuaUtil::Binding::pushString(lua, emptyString);
            std::string serialized = LuaUtil::serialize(lua, -1);
            lua_pop(lua, 1);
            EXPECT_EQ(serialized.size(), 2); // version, type
            LuaUtil::pushDeserialized(lua, serialized);
            ASSERT_TRUE(lua_type(lua, -1) == LUA_TSTRING);
            EXPECT_EQ(LuaUtil::Binding::checkString(lua, -1), emptyString);
        }
        {
            LuaUtil::Binding::pushString(lua, shortString);
            std::string serialized = LuaUtil::serialize(lua, -1);
            lua_pop(lua, 1);
            EXPECT_EQ(serialized.size(), 2 + shortString.size()); // version, type, str data
            LuaUtil::pushDeserialized(lua, serialized);
            ASSERT_TRUE(lua_type(lua, -1) == LUA_TSTRING);
            EXPECT_EQ(LuaUtil::Binding::checkString(lua, -1), shortString);
        }
        {
            LuaUtil::Binding::pushString(lua, longString);
            std::string serialized = LuaUtil::serialize(lua, -1);
            lua_pop(lua, 1);
            EXPECT_EQ(serialized.size(), 6 + longString.size()); // version, type, size, str data
            LuaUtil::pushDeserialized(lua, serialized);
            ASSERT_TRUE(lua_type(lua, -1) == LUA_TSTRING);
            EXPECT_EQ(LuaUtil::Binding::checkString(lua, -1), longString);
        }
    }

    TEST(LuaSerializationTest, Vector)
    {
        LuaUtil::LuaState vm(nullptr, nullptr);
        auto* lua = vm.unsafeState();
        glm::vec2 vec2(1, 2);
        glm::vec3 vec3(1, 2, 3);
        glm::vec4 vec4(1, 2, 3, 4);

        {
            LuaUtil::pushMathValue(lua, vec2);
            std::string serialized = LuaUtil::serialize(lua, -1);
            lua_pop(lua, 1);
            EXPECT_EQ(serialized.size(), 18); // version, type, 2x double
            LuaUtil::pushDeserialized(lua, serialized);
            const auto value = LuaUtil::readMathValue<glm::vec2>(lua, -1);
            ASSERT_TRUE(value);
            EXPECT_EQ(*value, vec2);
        }
        {
            LuaUtil::pushMathValue(lua, vec3);
            std::string serialized = LuaUtil::serialize(lua, -1);
            lua_pop(lua, 1);
            EXPECT_EQ(serialized.size(), 26); // version, type, 3x double
            LuaUtil::pushDeserialized(lua, serialized);
            const auto value = LuaUtil::readMathValue<glm::vec3>(lua, -1);
            ASSERT_TRUE(value);
            EXPECT_EQ(*value, vec3);
        }
        {
            LuaUtil::pushMathValue(lua, vec4);
            std::string serialized = LuaUtil::serialize(lua, -1);
            lua_pop(lua, 1);
            EXPECT_EQ(serialized.size(), 34); // version, type, 4x double
            LuaUtil::pushDeserialized(lua, serialized);
            const auto value = LuaUtil::readMathValue<glm::vec4>(lua, -1);
            ASSERT_TRUE(value);
            EXPECT_EQ(*value, vec4);
        }
    }

    TEST(LuaSerializationTest, Color)
    {
        LuaUtil::LuaState vm(nullptr, nullptr);
        auto* lua = vm.unsafeState();
        Misc::Color color(1, 1, 1, 1);

        {
            LuaUtil::pushMathValue(lua, color);
            std::string serialized = LuaUtil::serialize(lua, -1);
            lua_pop(lua, 1);
            EXPECT_EQ(serialized.size(), 18); // version, type, 4x float
            LuaUtil::pushDeserialized(lua, serialized);
            const auto value = LuaUtil::readMathValue<Misc::Color>(lua, -1);
            ASSERT_TRUE(value);
            EXPECT_EQ(*value, color);
        }
    }

    TEST(LuaSerializationTest, Transform)
    {
        LuaUtil::LuaState vm(nullptr, nullptr);
        auto* lua = vm.unsafeState();
        // glm::mat4 initializer lists columns (not rows) in the ctor; keep the wire test
        // simple with a distinct-value matrix so any byte reordering would be caught.
        glm::mat4 matrix(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16);
        LuaUtil::TransformM transM = LuaUtil::asTransform(matrix);
        glm::quat quat(4, 1, 2, 3); // glm::quat(w, x, y, z)
        LuaUtil::TransformQ transQ = LuaUtil::asTransform(quat);

        {
            LuaUtil::pushMathValue(lua, transM);
            std::string serialized = LuaUtil::serialize(lua, -1);
            lua_pop(lua, 1);
            EXPECT_EQ(serialized.size(), 130); // version, type, 16x double
            // Pin wire bytes: payload is 16 doubles in the same column-major order
            // pre-glm osg::Matrixf wrote them. Any layout drift breaks round-trip
            // with saves written by earlier versions.
            for (int i = 0; i < 16; ++i)
            {
                double value;
                std::memcpy(&value, serialized.data() + 2 + i * sizeof(double), sizeof(double));
                EXPECT_EQ(value, static_cast<double>(i + 1)) << "matrix payload byte " << i;
            }
            LuaUtil::pushDeserialized(lua, serialized);
            const auto value = LuaUtil::readMathValue<LuaUtil::TransformM>(lua, -1);
            ASSERT_TRUE(value);
            EXPECT_EQ(value->mM, transM.mM);
        }
        {
            LuaUtil::pushMathValue(lua, transQ);
            std::string serialized = LuaUtil::serialize(lua, -1);
            lua_pop(lua, 1);
            EXPECT_EQ(serialized.size(), 34); // version, type, 4x double
            // Pin wire bytes: payload is x, y, z, w as doubles.
            const double expected[4] = { 1.0, 2.0, 3.0, 4.0 };
            for (int i = 0; i < 4; ++i)
            {
                double value;
                std::memcpy(&value, serialized.data() + 2 + i * sizeof(double), sizeof(double));
                EXPECT_EQ(value, expected[i]) << "quat payload byte " << i;
            }
            LuaUtil::pushDeserialized(lua, serialized);
            const auto value = LuaUtil::readMathValue<LuaUtil::TransformQ>(lua, -1);
            ASSERT_TRUE(value);
            EXPECT_EQ(value->mQ, transQ.mQ);
        }
    }

    TEST(LuaSerializationTest, Table)
    {
        LuaUtil::LuaState vm(nullptr, nullptr);
        auto* lua = vm.unsafeState();
        TestingNumidium::runLua(
            lua, "return {aa = 1, ab = true, nested = {aa = 2, bb = 'something', [5] = -0.5}, nested_empty = {}}", 1);
        LuaUtil::pushMathValue(lua, glm::vec2(1, 2));
        lua_rawseti(lua, -2, 1);
        LuaUtil::pushMathValue(lua, glm::vec2(2, 1));
        lua_rawseti(lua, -2, 2);
        const auto serialized = LuaUtil::serialize(lua, -1);
        EXPECT_EQ(serialized.size(), 139);
        LuaUtil::pushDeserialized(lua, serialized);
        lua_setglobal(lua, "t");
        LuaUtil::pushDeserialized(lua, serialized, nullptr, true);
        lua_setglobal(lua, "ro_t");

        for (const std::string name : { "t", "ro_t" })
        {
            using TestingNumidium::evalLua;
            EXPECT_EQ(evalLua<int>(lua, name + ".aa"), 1);
            EXPECT_TRUE(evalLua<bool>(lua, name + ".ab"));
            EXPECT_EQ(evalLua<int>(lua, name + ".nested.aa"), 2);
            EXPECT_EQ(evalLua<std::string>(lua, name + ".nested.bb"), "something");
            EXPECT_DOUBLE_EQ(evalLua<double>(lua, name + ".nested[5]"), -0.5);
            TestingNumidium::runLua(lua, "return " + name + "[1], " + name + "[2]", 2);
            EXPECT_EQ(LuaUtil::readMathValue<glm::vec2>(lua, -2), glm::vec2(1, 2));
            EXPECT_EQ(LuaUtil::readMathValue<glm::vec2>(lua, -1), glm::vec2(2, 1));
            lua_pop(lua, 2);
        }
        EXPECT_NO_THROW(TestingNumidium::runLua(lua, "t.x = 5"));
        EXPECT_NO_THROW(TestingNumidium::runLua(lua, "t.nested.x = 5"));
        EXPECT_ERROR(TestingNumidium::runLua(lua, "ro_t.x = 5"), "attempt to index");
        EXPECT_ERROR(TestingNumidium::runLua(lua, "ro_t.nested.x = 5"), "attempt to index");
    }

    TEST(LuaSerializationTest, RemapVersionZeroRefNum)
    {
        LuaUtil::LuaState vm(nullptr, nullptr);
        auto* lua = vm.unsafeState();
        // Version, compact userdata tag, RefNum type name, index, content-file index.
        constexpr std::string_view saved(
            "\x00\xc0"
            "o\x78\x56\x34\x12\x03\x00\x00\x00",
            11);
        constexpr std::string_view remapped(
            "\x00\xc0"
            "o\x78\x56\x34\x12\x07\x00\x00\x00",
            11);
        const LuaUtil::BasicSerializer serializer([](int index) { return index + 4; });
        LuaUtil::pushDeserialized(lua, saved, &serializer);
        EXPECT_EQ(LuaUtil::serialize(lua, -1, &serializer), remapped);
        EXPECT_EQ(lua_gettop(lua), 1);
        lua_pop(lua, 1);
    }

    TEST(LuaSerializationTest, MalformedDataRestoresStack)
    {
        LuaUtil::LuaState vm(nullptr, nullptr);
        auto* lua = vm.unsafeState();
        lua_pushinteger(lua, 7);
        // Table with a key and a truncated long-string value.
        constexpr std::string_view truncated(
            "\x00\x03\x21"
            "k\x01\x02\x00\x00\x00"
            "x",
            10);
        EXPECT_ERROR(LuaUtil::pushDeserialized(lua, truncated), "Unexpected end of serialized data");
        EXPECT_EQ(lua_gettop(lua), 1);
        EXPECT_EQ(lua_tointeger(lua, -1), 7);
        lua_pop(lua, 1);
    }

    struct TestStruct1
    {
        double a, b;
    };
    struct TestStruct2
    {
        int a, b;
    };

    class TestSerializer final : public LuaUtil::UserdataSerializer
    {
        bool serialize(LuaUtil::BinaryData& out, lua_State* lua, int index) const override
        {
            if (const auto* data
                = static_cast<const TestStruct1*>(LuaUtil::Binding::testUserdata(lua, index, "TestStruct1")))
            {
                TestStruct1 t = *data;
                t.a = Misc::toLittleEndian(t.a);
                t.b = Misc::toLittleEndian(t.b);
                append(out, "ts1", &t, sizeof(t));
                return true;
            }
            if (const auto* data
                = static_cast<const TestStruct2*>(LuaUtil::Binding::testUserdata(lua, index, "TestStruct2")))
            {
                TestStruct2 t = *data;
                t.a = Misc::toLittleEndian(t.a);
                t.b = Misc::toLittleEndian(t.b);
                append(out, "test_struct2", &t, sizeof(t));
                return true;
            }
            return false;
        }

        bool deserialize(std::string_view typeName, std::string_view binaryData, lua_State* lua) const override
        {
            if (typeName == "ts1")
            {
                if (sizeof(TestStruct1) != binaryData.size())
                    throw std::runtime_error(
                        "Incorrect binaryData.size() for TestStruct1: " + std::to_string(binaryData.size()));
                TestStruct1 t;
                std::memcpy(&t, binaryData.data(), sizeof(t));
                t.a = Misc::fromLittleEndian(t.a);
                t.b = Misc::fromLittleEndian(t.b);
                LuaUtil::Binding::pushUserdata(lua, "TestStruct1", t);
                return true;
            }
            if (typeName == "test_struct2")
            {
                if (sizeof(TestStruct2) != binaryData.size())
                    throw std::runtime_error(
                        "Incorrect binaryData.size() for TestStruct2: " + std::to_string(binaryData.size()));
                TestStruct2 t;
                std::memcpy(&t, binaryData.data(), sizeof(t));
                t.a = Misc::fromLittleEndian(t.a);
                t.b = Misc::fromLittleEndian(t.b);
                LuaUtil::Binding::pushUserdata(lua, "TestStruct2", t);
                return true;
            }
            return false;
        }
    };

    TEST(LuaSerializationTest, UserdataSerializer)
    {
        LuaUtil::LuaState vm(nullptr, nullptr);
        auto* lua = vm.unsafeState();
        for (const char* name : { "TestStruct1", "TestStruct2" })
        {
            luaL_newmetatable(lua, name);
            lua_pop(lua, 1);
        }
        lua_newtable(lua);
        LuaUtil::Binding::pushUserdata(lua, "TestStruct1", TestStruct1{ 1.5, 2.5 });
        lua_setfield(lua, -2, "x");
        LuaUtil::Binding::pushUserdata(lua, "TestStruct2", TestStruct2{ 4, 3 });
        lua_setfield(lua, -2, "y");
        TestSerializer serializer;

        EXPECT_ERROR(LuaUtil::serialize(lua, -1), "Value is not serializable.");
        std::string serialized = LuaUtil::serialize(lua, -1, &serializer);
        EXPECT_ERROR(LuaUtil::pushDeserialized(lua, serialized), "Unknown type in serialized data:");
        LuaUtil::pushDeserialized(lua, serialized, &serializer);

        lua_getfield(lua, -1, "x");
        const auto& rx = *static_cast<const TestStruct1*>(luaL_checkudata(lua, -1, "TestStruct1"));
        lua_getfield(lua, -2, "y");
        const auto& ry = *static_cast<const TestStruct2*>(luaL_checkudata(lua, -1, "TestStruct2"));
        EXPECT_EQ(rx.a, 1.5);
        EXPECT_EQ(rx.b, 2.5);
        EXPECT_EQ(ry.a, 4);
        EXPECT_EQ(ry.b, 3);
    }

}
