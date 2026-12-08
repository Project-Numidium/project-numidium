#include <gtest/gtest.h>

#include <yaml-cpp/yaml.h>

#include <components/lua/luastateptr.hpp>
#include <components/lua/yamlloader.hpp>

namespace
{
    using LuaUtil::Binding::StackGuard;

    template <class T>
    bool checkNumber(lua_State* lua, const std::string& input, T expected)
    {
        StackGuard guard(lua);
        LuaUtil::pushYaml(lua, input);
        return lua_type(lua, -1) == LUA_TNUMBER && lua_tonumber(lua, -1) == expected;
    }

    bool checkBool(lua_State* lua, const std::string& input, bool expected)
    {
        StackGuard guard(lua);
        LuaUtil::pushYaml(lua, input);
        return lua_isboolean(lua, -1) && (lua_toboolean(lua, -1) != 0) == expected;
    }

    bool checkNil(lua_State* lua, const std::string& input)
    {
        StackGuard guard(lua);
        LuaUtil::pushYaml(lua, input);
        return lua_isnil(lua, -1);
    }

    bool checkNan(lua_State* lua, const std::string& input)
    {
        StackGuard guard(lua);
        LuaUtil::pushYaml(lua, input);
        return lua_type(lua, -1) == LUA_TNUMBER && std::isnan(lua_tonumber(lua, -1));
    }

    bool checkString(lua_State* lua, const std::string& input, std::string_view expected)
    {
        StackGuard guard(lua);
        LuaUtil::pushYaml(lua, input);
        return lua_type(lua, -1) == LUA_TSTRING && LuaUtil::Binding::checkString(lua, -1) == expected;
    }

    bool checkString(lua_State* lua, const std::string& input)
    {
        return checkString(lua, input, input);
    }

    void pushField(lua_State* lua, const char* key)
    {
        lua_getfield(lua, -1, key);
    }
    void pushField(lua_State* lua, int key)
    {
        lua_rawgeti(lua, -1, key);
    }

    template <class T, class... Keys>
    void expectField(lua_State* lua, int table, const T& expected, Keys... keys)
    {
        StackGuard guard(lua);
        lua_pushvalue(lua, table);
        (pushField(lua, keys), ...);
        if constexpr (std::is_same_v<T, std::nullptr_t>)
            EXPECT_TRUE(lua_isnil(lua, -1));
        else if constexpr (std::is_same_v<T, bool>)
            EXPECT_EQ(LuaUtil::Binding::checkBoolean(lua, -1), expected);
        else if constexpr (std::is_arithmetic_v<T>)
            EXPECT_EQ(LuaUtil::Binding::checkNumber(lua, -1), expected);
        else
            EXPECT_EQ(LuaUtil::Binding::checkString(lua, -1), expected);
    }

    TEST(LuaUtilYamlLoader, ScalarTypeDeduction)
    {
        LuaUtil::LuaStatePtr vm(luaL_newstate());
        auto* lua = vm.get();

        ASSERT_TRUE(checkNil(lua, "null"));
        ASSERT_TRUE(checkNil(lua, "Null"));
        ASSERT_TRUE(checkNil(lua, "NULL"));
        ASSERT_TRUE(checkNil(lua, "~"));
        ASSERT_TRUE(checkNil(lua, ""));
        ASSERT_FALSE(checkNil(lua, "NUll"));
        ASSERT_TRUE(checkString(lua, "NUll"));
        ASSERT_TRUE(checkString(lua, "'null'", "null"));

        ASSERT_TRUE(checkNumber(lua, "017", 17));
        ASSERT_TRUE(checkNumber(lua, "-017", -17));
        ASSERT_TRUE(checkNumber(lua, "+017", 17));
        ASSERT_TRUE(checkNumber(lua, "17", 17));
        ASSERT_TRUE(checkNumber(lua, "-17", -17));
        ASSERT_TRUE(checkNumber(lua, "+17", 17));
        ASSERT_TRUE(checkNumber(lua, "0o17", 15));
        ASSERT_TRUE(checkString(lua, "-0o17"));
        ASSERT_TRUE(checkString(lua, "+0o17"));
        ASSERT_TRUE(checkString(lua, "0b1"));
        ASSERT_TRUE(checkString(lua, "1:00"));
        ASSERT_TRUE(checkString(lua, "'17'", "17"));
        ASSERT_TRUE(checkNumber(lua, "0x17", 23));
        ASSERT_TRUE(checkString(lua, "'-0x17'", "-0x17"));
        ASSERT_TRUE(checkString(lua, "'+0x17'", "+0x17"));

        ASSERT_TRUE(checkNumber(lua, "2.1e-05", 2.1e-5));
        ASSERT_TRUE(checkNumber(lua, "-2.1e-05", -2.1e-5));
        ASSERT_TRUE(checkNumber(lua, "+2.1e-05", 2.1e-5));
        ASSERT_TRUE(checkNumber(lua, "2.1e+5", 210000));
        ASSERT_TRUE(checkNumber(lua, "-2.1e+5", -210000));
        ASSERT_TRUE(checkNumber(lua, "+2.1e+5", 210000));
        ASSERT_TRUE(checkNumber(lua, "0.27", 0.27));
        ASSERT_TRUE(checkNumber(lua, "-0.27", -0.27));
        ASSERT_TRUE(checkNumber(lua, "+0.27", 0.27));
        ASSERT_TRUE(checkNumber(lua, "2.7", 2.7));
        ASSERT_TRUE(checkNumber(lua, "-2.7", -2.7));
        ASSERT_TRUE(checkNumber(lua, "+2.7", 2.7));
        ASSERT_TRUE(checkNumber(lua, ".27", 0.27));
        ASSERT_TRUE(checkNumber(lua, "-.27", -0.27));
        ASSERT_TRUE(checkNumber(lua, "+.27", 0.27));
        ASSERT_TRUE(checkNumber(lua, "27.", 27.0));
        ASSERT_TRUE(checkNumber(lua, "-27.", -27.0));
        ASSERT_TRUE(checkNumber(lua, "+27.", 27.0));

        ASSERT_TRUE(checkNan(lua, ".nan"));
        ASSERT_TRUE(checkNan(lua, ".NaN"));
        ASSERT_TRUE(checkNan(lua, ".NAN"));
        ASSERT_FALSE(checkNan(lua, "nan"));
        ASSERT_FALSE(checkNan(lua, ".nAn"));
        ASSERT_TRUE(checkString(lua, "'.nan'", ".nan"));
        ASSERT_TRUE(checkString(lua, ".nAn"));

        ASSERT_TRUE(checkNumber(lua, "1.7976931348623157E+308", std::numeric_limits<double>::max()));
        ASSERT_TRUE(checkNumber(lua, "-1.7976931348623157E+308", std::numeric_limits<double>::lowest()));
        ASSERT_TRUE(checkNumber(lua, "2.2250738585072014e-308", std::numeric_limits<double>::min()));
        ASSERT_TRUE(checkNumber(lua, ".inf", std::numeric_limits<double>::infinity()));
        ASSERT_TRUE(checkNumber(lua, "+.inf", std::numeric_limits<double>::infinity()));
        ASSERT_TRUE(checkNumber(lua, "-.inf", -std::numeric_limits<double>::infinity()));
        ASSERT_TRUE(checkNumber(lua, ".Inf", std::numeric_limits<double>::infinity()));
        ASSERT_TRUE(checkNumber(lua, "+.Inf", std::numeric_limits<double>::infinity()));
        ASSERT_TRUE(checkNumber(lua, "-.Inf", -std::numeric_limits<double>::infinity()));
        ASSERT_TRUE(checkNumber(lua, ".INF", std::numeric_limits<double>::infinity()));
        ASSERT_TRUE(checkNumber(lua, "+.INF", std::numeric_limits<double>::infinity()));
        ASSERT_TRUE(checkNumber(lua, "-.INF", -std::numeric_limits<double>::infinity()));
        ASSERT_TRUE(checkString(lua, ".INf"));
        ASSERT_TRUE(checkString(lua, "-.INf"));
        ASSERT_TRUE(checkString(lua, "+.INf"));

        ASSERT_TRUE(checkBool(lua, "true", true));
        ASSERT_TRUE(checkBool(lua, "false", false));
        ASSERT_TRUE(checkBool(lua, "True", true));
        ASSERT_TRUE(checkBool(lua, "False", false));
        ASSERT_TRUE(checkBool(lua, "TRUE", true));
        ASSERT_TRUE(checkBool(lua, "FALSE", false));
        ASSERT_TRUE(checkString(lua, "y"));
        ASSERT_TRUE(checkString(lua, "n"));
        ASSERT_TRUE(checkString(lua, "On"));
        ASSERT_TRUE(checkString(lua, "Off"));
        ASSERT_TRUE(checkString(lua, "YES"));
        ASSERT_TRUE(checkString(lua, "NO"));
        ASSERT_TRUE(checkString(lua, "TrUe"));
        ASSERT_TRUE(checkString(lua, "FaLsE"));
        ASSERT_TRUE(checkString(lua, "'true'", "true"));
    }

    TEST(LuaUtilYamlLoader, DepthLimit)
    {
        LuaUtil::LuaStatePtr vm(luaL_newstate());
        auto* lua = vm.get();

        const std::string input = R"(
            array1: &array1_alias
              [
                 <: *array1_alias,
                 foo
              ]
            )";

        bool depthExceptionThrown = false;
        try
        {
            YAML::Node root = YAML::Load(input);
            LuaUtil::pushYaml(lua, input);
        }
        catch (const std::runtime_error& e)
        {
            ASSERT_EQ(std::string(e.what()), "Maximum layers depth exceeded, probably caused by a circular reference");
            depthExceptionThrown = true;
        }

        ASSERT_TRUE(depthExceptionThrown);
    }

    TEST(LuaUtilYamlLoader, Collections)
    {
        LuaUtil::LuaStatePtr vm(luaL_newstate());
        auto* lua = vm.get();

        LuaUtil::pushYaml(lua, "{ x: , y: 2, 4: 5 }");
        const int map = lua_gettop(lua);
        expectField(lua, map, nullptr, "x");
        expectField(lua, map, 2, "y");
        expectField(lua, map, 5, 4);

        LuaUtil::pushYaml(lua, "[ 3, 4 ]");
        const int array = lua_gettop(lua);
        expectField(lua, array, 3, 1);

        LuaUtil::pushYaml(lua, "{}");
        const int emptyTable = lua_gettop(lua);
        lua_pushnil(lua);
        EXPECT_EQ(lua_next(lua, emptyTable), 0);

        LuaUtil::pushYaml(lua, "[]");
        const int emptyArray = lua_gettop(lua);
        lua_pushnil(lua);
        EXPECT_EQ(lua_next(lua, emptyArray), 0);

        lua_settop(lua, 0);
        ASSERT_THROW(LuaUtil::pushYaml(lua, "{ null: 1 }"), std::runtime_error);
        ASSERT_THROW(LuaUtil::pushYaml(lua, "{ .nan: 1 }"), std::runtime_error);
        EXPECT_EQ(lua_gettop(lua), 0);

        const std::string scalarArrayInput = R"(
            - First Scalar
            - 1
            - true)";

        LuaUtil::pushYaml(lua, scalarArrayInput);
        const int scalarArray = lua_gettop(lua);
        expectField(lua, scalarArray, "First Scalar", 1);
        expectField(lua, scalarArray, 1, 2);
        expectField(lua, scalarArray, true, 3);

        const std::string scalarMapWithCommentsInput = R"(
            string: 'str' # String value
            integer: 65 # Integer value
            float: 0.278 # Float value
            bool: false # Boolean value)";

        LuaUtil::pushYaml(lua, scalarMapWithCommentsInput);
        const int scalarMapWithComments = lua_gettop(lua);
        expectField(lua, scalarMapWithComments, "str", "string");
        expectField(lua, scalarMapWithComments, 65, "integer");
        expectField(lua, scalarMapWithComments, 0.278, "float");
        expectField(lua, scalarMapWithComments, false, "bool");

        const std::string mapOfArraysInput = R"(
            x:
            - 2
            - 7
            - true
            y:
            - aaa
            - false
            - 1)";

        LuaUtil::pushYaml(lua, mapOfArraysInput);
        const int mapOfArrays = lua_gettop(lua);
        expectField(lua, mapOfArrays, true, "x", 3);
        expectField(lua, mapOfArrays, "aaa", "y", 1);

        const std::string arrayOfMapsInput = R"(
            -
              name: Name1
              hr:   65
              avg:  0.278
            -
              name: Name2
              hr:   63
              avg:  0.288)";

        LuaUtil::pushYaml(lua, arrayOfMapsInput);
        const int arrayOfMaps = lua_gettop(lua);
        expectField(lua, arrayOfMaps, 0.278, 1, "avg");
        expectField(lua, arrayOfMaps, "Name2", 2, "name");

        const std::string arrayOfArraysInput = R"(
            - [Name1, 65, 0.278]
            - [Name2  , 63, 0.288])";

        LuaUtil::pushYaml(lua, arrayOfArraysInput);
        const int arrayOfArrays = lua_gettop(lua);
        expectField(lua, arrayOfArrays, 65, 1, 2);
        expectField(lua, arrayOfArrays, "Name2", 2, 1);

        const std::string mapOfMapsInput = R"(
            Name1: {hr: 65, avg: 0.278}
            Name2 : {
                hr: 63,
                avg: 0.288,
             })";

        LuaUtil::pushYaml(lua, mapOfMapsInput);
        const int mapOfMaps = lua_gettop(lua);
        expectField(lua, mapOfMaps, 65, "Name1", "hr");
        expectField(lua, mapOfMaps, 0.288, "Name2", "avg");
    }

    TEST(LuaUtilYamlLoader, Structures)
    {
        LuaUtil::LuaStatePtr vm(luaL_newstate());
        auto* lua = vm.get();

        const std::string twoDocumentsInput
            = "---\n"
              "    - First Scalar\n"
              "    - 2\n"
              "    - true\n"
              "\n"
              "---\n"
              "    - Second Scalar\n"
              "    - 3\n"
              "    - false";

        LuaUtil::pushYaml(lua, twoDocumentsInput);
        const int twoDocuments = lua_gettop(lua);
        expectField(lua, twoDocuments, "First Scalar", 1, 1);
        expectField(lua, twoDocuments, false, 2, 3);

        const std::string anchorInput = R"(---
            x:
            - Name1
            # Following node labeled as "a"
            - &a Value1
            y:
            - *a # Subsequent occurrence
            - Name2)";

        LuaUtil::pushYaml(lua, anchorInput);
        const int anchor = lua_gettop(lua);
        expectField(lua, anchor, "Value1", "y", 1);

        const std::string compoundKeyInput = R"(
            ? - String1
              - String2
            : - 1

            ? [ String3,
                String4 ]
            : [ 2, 3, 4 ])";

        ASSERT_THROW(LuaUtil::pushYaml(lua, compoundKeyInput), std::runtime_error);

        const std::string compactNestedMappingInput = R"(
            - item    : Item1
              quantity: 2
            - item    : Item2
              quantity: 4
            - item    : Item3
              quantity: 11)";

        LuaUtil::pushYaml(lua, compactNestedMappingInput);
        const int compactNestedMapping = lua_gettop(lua);
        expectField(lua, compactNestedMapping, 4, 2, "quantity");
    }

    TEST(LuaUtilYamlLoader, Scalars)
    {
        LuaUtil::LuaStatePtr vm(luaL_newstate());
        auto* lua = vm.get();

        const std::string literalScalarInput = R"(--- |
              a
              b
              c)";

        ASSERT_TRUE(checkString(lua, literalScalarInput, "a\nb\nc"));

        const std::string foldedScalarInput = R"(--- >
              a
              b
              c)";

        ASSERT_TRUE(checkString(lua, foldedScalarInput, "a b c"));

        const std::string multiLinePlanarScalarsInput = R"(
            plain:
              This unquoted scalar
              spans many lines.

            quoted: "So does this
              quoted scalar.\n")";

        LuaUtil::pushYaml(lua, multiLinePlanarScalarsInput);
        const int multiLinePlanarScalars = lua_gettop(lua);
        expectField(lua, multiLinePlanarScalars, "This unquoted scalar spans many lines.", "plain");
        expectField(lua, multiLinePlanarScalars, "So does this quoted scalar.\n", "quoted");
    }
}
