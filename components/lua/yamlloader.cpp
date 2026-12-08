#include "yamlloader.hpp"

#include "binding.hpp"

#include <charconv>
#include <cmath>
#include <format>
#include <limits>
#include <regex>
#include <stdexcept>
#include <system_error>
#include <vector>

#include <yaml-cpp/yaml.h>

#include <components/misc/strings/algorithm.hpp>

namespace LuaUtil
{
    namespace
    {
        constexpr uint64_t maxDepth = 250;

        enum class ScalarType
        {
            Boolean,
            Decimal,
            Float,
            Hexadecimal,
            Infinity,
            NotNumber,
            Null,
            Octal,
            String
        };

        void pushNode(lua_State* lua, const YAML::Node& node, uint64_t depth);

        void pushMap(lua_State* lua, const YAML::Node& node, uint64_t depth);

        void pushArray(lua_State* lua, const YAML::Node& node, uint64_t depth);

        ScalarType getScalarType(const YAML::Node& node);

        void pushScalar(lua_State* lua, const YAML::Node& node);

        [[noreturn]] void nodeError(const YAML::Node& node, const std::string& message);

        void appendNode(lua_State* lua, const YAML::Node& node, uint64_t depth)
        {
            const auto index = static_cast<int>(lua_objlen(lua, -1)) + 1;
            pushNode(lua, node, depth);
            lua_rawseti(lua, -2, index);
        }

        void pushDocuments(lua_State* lua, const std::vector<YAML::Node>& rootNodes)
        {
            const int top = lua_gettop(lua);
            if (!lua_checkstack(lua, 1))
                throw std::runtime_error("not enough Lua stack space to load YAML");
            try
            {
                if (rootNodes.empty())
                {
                    lua_pushnil(lua);
                    return;
                }

                if (rootNodes.size() == 1)
                    return pushNode(lua, rootNodes.front(), 0);

                lua_newtable(lua);
                for (const auto& root : rootNodes)
                    appendNode(lua, root, 1);
            }
            catch (const std::runtime_error&)
            {
                lua_settop(lua, top);
                throw;
            }
        }

        void pushNode(lua_State* lua, const YAML::Node& node, uint64_t depth)
        {
            if (depth >= maxDepth)
                throw std::runtime_error("Maximum layers depth exceeded, probably caused by a circular reference");
            if (!lua_checkstack(lua, 1))
                throw std::runtime_error("not enough Lua stack space to load YAML");

            ++depth;

            if (node.IsMap())
                return pushMap(lua, node, depth);
            else if (node.IsSequence())
                return pushArray(lua, node, depth);
            else if (node.IsScalar())
                return pushScalar(lua, node);
            else if (node.IsNull())
                return lua_pushnil(lua);

            nodeError(node, "An unknown YAML node encountered");
        }

        void pushMap(lua_State* lua, const YAML::Node& node, uint64_t depth)
        {
            lua_newtable(lua);

            for (const auto& pair : node)
            {
                if (pair.first.IsMap())
                    nodeError(pair.first, "Only scalar nodes can be used as keys, encountered map instead");
                if (pair.first.IsSequence())
                    nodeError(pair.first, "Only scalar nodes can be used as keys, encountered array instead");
                if (pair.first.IsNull())
                    nodeError(pair.first, "Only scalar nodes can be used as keys, encountered null instead");

                pushNode(lua, pair.first, depth);
                if (lua_isnil(lua, -1))
                    nodeError(pair.first, "Only scalar nodes can be used as keys, encountered null instead");
                if (lua_type(lua, -1) == LUA_TNUMBER && std::isnan(lua_tonumber(lua, -1)))
                    nodeError(pair.first, "Only scalar nodes can be used as keys, encountered nan instead");

                pushNode(lua, pair.second, depth);
                lua_rawset(lua, -3);
            }
        }

        void pushArray(lua_State* lua, const YAML::Node& node, uint64_t depth)
        {
            lua_newtable(lua);
            for (const auto& child : node)
                appendNode(lua, child, depth);
        }

        ScalarType getScalarType(const YAML::Node& node)
        {
            const auto& tag = node.Tag();
            const auto& value = node.Scalar();
            if (tag == "!")
                return ScalarType::String;

            // Note that YAML allows to explicitely specify a scalar type via tag (e.g. "!!bool"), but it makes no
            // sense in Lua:
            // 1. Both integers and floats use the "number" type prior to Lua 5.3
            // 2. Strings can be quoted, which is more readable than "!!str"
            // 3. Most of possible conversions are invalid or their result is unclear
            // So ignore this feature for now.
            if (tag != "?")
                nodeError(node, "An invalid tag '" + tag + "' encountered");

            if (value.empty())
                return ScalarType::Null;

            // Resolve type according to YAML 1.2 Core Schema (see https://yaml.org/spec/1.2.2/#103-core-schema)
            static const std::regex boolRegex("true|True|TRUE|false|False|FALSE", std::regex_constants::extended);
            if (std::regex_match(node.Scalar(), boolRegex))
                return ScalarType::Boolean;

            static const std::regex decimalRegex("[-+]?[0-9]+", std::regex_constants::extended);
            if (std::regex_match(node.Scalar(), decimalRegex))
                return ScalarType::Decimal;

            static const std::regex floatRegex(
                "[-+]?([.][0-9]+|[0-9]+([.][0-9]*)?)([eE][-+]?[0-9]+)?", std::regex_constants::extended);
            if (std::regex_match(node.Scalar(), floatRegex))
                return ScalarType::Float;

            static const std::regex octalRegex("0o[0-7]+", std::regex_constants::extended);
            if (std::regex_match(node.Scalar(), octalRegex))
                return ScalarType::Octal;

            static const std::regex hexdecimalRegex("0x[0-9a-fA-F]+", std::regex_constants::extended);
            if (std::regex_match(node.Scalar(), hexdecimalRegex))
                return ScalarType::Hexadecimal;

            static const std::regex infinityRegex("[-+]?([.]inf|[.]Inf|[.]INF)", std::regex_constants::extended);
            if (std::regex_match(node.Scalar(), infinityRegex))
                return ScalarType::Infinity;

            static const std::regex nanRegex("[.]nan|[.]NaN|[.]NAN", std::regex_constants::extended);
            if (std::regex_match(node.Scalar(), nanRegex))
                return ScalarType::NotNumber;

            static const std::regex nullRegex("null|Null|NULL|~", std::regex_constants::extended);
            if (std::regex_match(node.Scalar(), nullRegex))
                return ScalarType::Null;

            return ScalarType::String;
        }

        void pushScalar(lua_State* lua, const YAML::Node& node)
        {
            auto type = getScalarType(node);
            const auto& value = node.Scalar();

            switch (type)
            {
                case ScalarType::Null:
                    return lua_pushnil(lua);
                case ScalarType::String:
                    return Binding::pushString(lua, value);
                case ScalarType::NotNumber:
                    return lua_pushnumber(lua, std::nan(""));
                case ScalarType::Infinity:
                {
                    if (!value.empty() && value[0] == '-')
                        return lua_pushnumber(lua, -std::numeric_limits<double>::infinity());

                    return lua_pushnumber(lua, std::numeric_limits<double>::infinity());
                }
                case ScalarType::Boolean:
                {
                    if (Misc::StringUtils::ciEqual(value, "true"))
                        return lua_pushboolean(lua, true);

                    if (Misc::StringUtils::ciEqual(value, "false"))
                        return lua_pushboolean(lua, false);

                    nodeError(node, "Can not read a boolean value '" + value + "'");
                }
                case ScalarType::Decimal:
                {
                    int offset = 0;

                    // std::from_chars does not support "+" sign
                    if (!value.empty() && value[0] == '+')
                        ++offset;

                    int result = 0;
                    const auto status = std::from_chars(value.data() + offset, value.data() + value.size(), result);
                    if (status.ec == std::errc())
                        return lua_pushinteger(lua, result);

                    nodeError(node, "Can not read a decimal value '" + value + "'");
                }
                case ScalarType::Float:
                {
                    // Not all compilers support std::from_chars for floats
                    double result = 0.0;
                    bool success = YAML::convert<double>::decode(node, result);
                    if (success)
                        return lua_pushnumber(lua, result);

                    nodeError(node, "Can not read a float value '" + value + "'");
                }
                case ScalarType::Hexadecimal:
                {
                    int result = 0;
                    const auto status = std::from_chars(value.data() + 2, value.data() + value.size(), result, 16);
                    if (status.ec == std::errc())
                        return lua_pushinteger(lua, result);

                    nodeError(node, "Can not read a hexadecimal value '" + value + "'");
                }
                case ScalarType::Octal:
                {
                    int result = 0;
                    const auto status = std::from_chars(value.data() + 2, value.data() + value.size(), result, 8);
                    if (status.ec == std::errc())
                        return lua_pushinteger(lua, result);

                    nodeError(node, "Can not read an octal value '" + value + "'");
                }
                default:
                    nodeError(node, "An unknown scalar '" + value + "' encountered");
            }
        }

        [[noreturn]] void nodeError(const YAML::Node& node, const std::string& message)
        {
            const auto& mark = node.Mark();
            std::string error
                = std::format(" at line={} column={} position={}", mark.line + 1, mark.column + 1, mark.pos + 1);
            throw std::runtime_error(message + error);
        }
    }

    void pushYaml(lua_State* lua, const std::string& input)
    {
        pushDocuments(lua, YAML::LoadAll(input));
    }

    void pushYaml(lua_State* lua, std::istream& input)
    {
        pushDocuments(lua, YAML::LoadAll(input));
    }
}
