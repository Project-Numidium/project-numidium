#include "functions.hpp"
#include "context.hpp"
#include "runtime.hpp"
#include <components/debug/debuglog.hpp>
#include <components/lua/binding.hpp>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace OBScript
{
    namespace
    {
        using namespace LuaUtil::Binding;
        using Bytes = std::string_view;

        Bytes take(Bytes& bytes, size_t count)
        {
            if (bytes.size() < count)
                throw std::runtime_error("Truncated SCDA payload");
            const auto result = bytes.substr(0, count);
            bytes.remove_prefix(count);
            return result;
        }

        template <class T = std::uint16_t>
        T read(Bytes& bytes)
        {
            T value;
            std::memcpy(&value, take(bytes, sizeof(T)).data(), sizeof(T));
            return value;
        }

        struct Instruction
        {
            unsigned mOp, mReceiver;
            Bytes mData;
        };

        Instruction next(Bytes& bytes)
        {
            // A reference prefix uses its size word as a one-based SCRO/SCRV index.
            unsigned op = read(bytes);
            unsigned receiver = 0;
            if (op == 0x1c)
            {
                receiver = read(bytes);
                op = read(bytes);
            }
            return { op, receiver, take(bytes, read(bytes)) };
        }

        // Callback stack slots are the server context, current script owner and
        // the program-local reference table. Never retain a world handle in code.
        struct Frame
        {
            lua_State* lua;

            void method(const char* name) const
            {
                lua_getfield(lua, 1, name);
                lua_pushvalue(lua, 1);
            }

            std::optional<double> unsupported(Bytes message) const
            {
                StackGuard guard(lua);
                method("Warn");
                pushString(lua, message);
                call(lua, 2, 0);
                return {};
            }

            void reference(unsigned slot) const
            {
                if (!slot)
                {
                    lua_pushvalue(lua, 2);
                    return;
                }
                lua_rawgeti(lua, 3, slot);
                if (!lua_istable(lua, -1))
                    throw std::runtime_error("Unknown SCRO slot");
                lua_getfield(lua, -1, "Variable");
                if (lua_isnil(lua, -1))
                {
                    lua_pop(lua, 1);
                    return;
                }
                const auto variable = static_cast<unsigned>(checkNumber(lua, -1));
                lua_pop(lua, 2);
                method("Resolve");
                lua_pushnumber(lua, local(0, variable));
                call(lua, 2, 1);
                if (!lua_istable(lua, -1))
                    throw std::runtime_error("Unbound SCRV slot");
            }

            double local(unsigned receiver, unsigned slot) const
            {
                StackGuard guard(lua);
                method("Read");
                reference(receiver);
                lua_pushnumber(lua, slot);
                call(lua, 3, 1);
                return checkNumber(lua, -1);
            }

            std::optional<double> command(const Instruction& instruction) const
            {
                StackGuard guard(lua);
                auto bytes = instruction.mData;
                method("Command");
                // An absent handler must be diagnosed even when the payload uses
                // a type the VM cannot decode yet (e.g. MessageBox strings).
                if (lua_iscfunction(lua, -2))
                {
                    lua_rawgetfield(lua, LUA_REGISTRYINDEX, "Numidium.OBScript.Commands");
                    if (lua_istable(lua, -1))
                    {
                        lua_rawgeti(lua, -1, instruction.mOp);
                        if (!lua_isfunction(lua, -1))
                        {
                            reportMissingCommand(lua, instruction.mOp, bytes.empty() ? 0 : read(bytes));
                            return {};
                        }
                        lua_pop(lua, 1);
                    }
                    lua_pop(lua, 1);
                }
                lua_pushnumber(lua, instruction.mOp);
                reference(instruction.mReceiver);
                lua_newtable(lua);
                const int count = bytes.empty() ? 0 : read(bytes);
                for (int i = 1; i <= count; ++i)
                {
                    if (i == 1 && signature(instruction.mOp - 0x1000).mLeadingEnum)
                        lua_pushnumber(lua, read(bytes));
                    else
                        switch (const auto tag = read<unsigned char>(bytes))
                        {
                            case 'r':
                                reference(read(bytes));
                                break;
                            case 'n':
                                lua_pushnumber(lua, read<std::int32_t>(bytes));
                                break;
                            case 'z':
                                lua_pushnumber(lua, read<double>(bytes));
                                break;
                            case 's':
                            case 'f':
                                lua_pushnumber(lua, local(0, read(bytes)));
                                break;
                            default:
                                return unsupported(std::format("unsupported argument {} tag 0x{:02X} for {} (opcode 0x{:04X})",
                                    i, tag, TES4::label(instruction.mOp), instruction.mOp));
                        }
                    lua_rawseti(lua, -2, i);
                }
                call(lua, 4, 1);
                if (lua_isnumber(lua, -1))
                    return checkNumber(lua, -1);
                return {};
            }

            std::optional<double> expression(Bytes& data) const
            {
                auto bytes = take(data, read(data));
                std::vector<double> stack;
                unsigned receiver = 0;
                while (!bytes.empty())
                {
                    const char tag = bytes.front();
                    if (tag == ' ')
                        bytes.remove_prefix(1);
                    else if (tag == 'r')
                    {
                        bytes.remove_prefix(1);
                        receiver = read(bytes);
                    }
                    else if (tag == 's' || tag == 'f')
                    {
                        bytes.remove_prefix(1);
                        stack.push_back(local(receiver, read(bytes)));
                        receiver = 0;
                    }
                    else if (tag == 'Z')
                    {
                        // Reference-valued expressions use a local SCRO slot. Resolve
                        // before comparing against a GetCombatTarget result.
                        bytes.remove_prefix(1);
                        StackGuard guard(lua);
                        reference(read(bytes));
                        lua_getfield(lua, -1, "Form");
                        stack.push_back(checkNumber(lua, -1));
                    }
                    else if (tag == 'G')
                    {
                        // A global expression operand indexes the same SCRO table
                        // as GetGlobalValue. Delegate its value to the same handler.
                        bytes.remove_prefix(1);
                        StackGuard guard(lua);
                        method("Command");
                        lua_pushinteger(lua, TES4::opcodeBase + 74);
                        reference(0);
                        lua_newtable(lua);
                        reference(read(bytes));
                        lua_rawseti(lua, -2, 1);
                        call(lua, 4, 1);
                        if (!lua_isnumber(lua, -1))
                            return {};
                        stack.push_back(checkNumber(lua, -1));
                    }
                    else if (tag == 'X')
                    {
                        bytes.remove_prefix(1);
                        auto instruction = next(bytes);
                        instruction.mReceiver = receiver;
                        const auto result = command(instruction);
                        if (!result)
                            return {};
                        stack.push_back(*result);
                        receiver = 0;
                    }
                    else
                    {
                        const auto token = take(bytes, std::min(bytes.size(), bytes.find(' ')));
                        double number = 0;
                        const auto [end, error] = std::from_chars(token.data(), token.data() + token.size(), number);
                        if (error == std::errc{} && end == token.data() + token.size())
                        {
                            stack.push_back(number);
                            continue;
                        }
                        if (token == "~" && !stack.empty())
                        {
                            stack.back() = -stack.back();
                            continue;
                        }
                        if (stack.size() < 2)
                            return unsupported(std::format("invalid or unsupported expression token {:.32}", token));
                        const auto b = stack.back();
                        stack.pop_back();
                        auto& a = stack.back();
                        if (token == "+")
                            a += b;
                        else if (token == "-")
                            a -= b;
                        else if (token == "*")
                            a *= b;
                        else if (token == "/" && b != 0)
                            a /= b;
                        else if (token == "%" && b != 0)
                            a = std::fmod(a, b);
                        else if (token == "==")
                            a = a == b;
                        else if (token == "!=")
                            a = a != b;
                        else if (token == ">")
                            a = a > b;
                        else if (token == ">=")
                            a = a >= b;
                        else if (token == "<")
                            a = a < b;
                        else if (token == "<=")
                            a = a <= b;
                        else if (token == "&&")
                            a = a != 0 && b != 0;
                        else if (token == "||")
                            a = a != 0 || b != 0;
                        else
                            return unsupported(std::format("unsupported expression operator {:.32}", token));
                    }
                }
                if (stack.size() != 1 || !std::isfinite(stack.back()))
                    return unsupported("invalid expression result");
                return stack.back();
            }

            void run(Bytes bytes) const
            {
                struct Branch
                {
                    bool mParent, mTaken;
                };
                std::vector<Branch> branches;
                bool active = true;
                // These are forward-only blocks. An independent budget also caps malformed content.
                unsigned budget = 20000;
                while (!bytes.empty())
                {
                    if (!budget--)
                        throw std::runtime_error("SCDA instruction limit");
                    const auto remaining = bytes.size();
                    auto instruction = next(bytes);
                    const auto op = instruction.mOp;
                    auto data = instruction.mData;
                    if (op >= 0x16 && op <= 0x19)
                    {
                        if (op == 0x16)
                            branches.push_back({ active, false });
                        // Like MWScript's ScriptParser, skip a surplus endif. Only a bare
                        // four-byte instruction is harmless, never a receiver or payload.
                        if (op == 0x19 && branches.empty() && remaining - bytes.size() == 4)
                        {
                            report(lua, "SCDA compatibility: ignoring endif without matching if");
                            continue;
                        }
                        if (branches.empty())
                            throw std::runtime_error("Unbalanced SCDA branch");
                        auto& branch = branches.back();
                        if (op == 0x19)
                        {
                            active = branch.mParent;
                            branches.pop_back();
                            continue;
                        }
                        active = branch.mParent && !branch.mTaken;
                        if (active && op != 0x17)
                        {
                            read(data);
                            const auto result = expression(data);
                            // An unknown predicate cannot authorize an else clause.
                            branch.mTaken = !result || *result != 0;
                            active = result && *result != 0;
                        }
                    }
                    else if (!active)
                        continue;
                    else if (op == 0x1e)
                        return;
                    else if (op == 0x15)
                    {
                        auto type = read<char>(data);
                        unsigned receiver = 0;
                        if (type == 'r')
                        {
                            receiver = read(data);
                            type = read<char>(data);
                        }
                        const auto slot = read(data);
                        if (type != 's' && type != 'f')
                        {
                            unsupported(std::format("unsupported assignment tag 0x{:02X}", static_cast<unsigned char>(type)));
                            continue;
                        }
                        if (const auto value = expression(data))
                        {
                            method("Write");
                            reference(receiver);
                            lua_pushnumber(lua, slot);
                            lua_pushnumber(lua, type == 's' ? std::trunc(*value) : *value);
                            call(lua, 4, 0);
                        }
                    }
                    else if (op >= 0x1000)
                        command(instruction);
                    else
                        unsupported(std::format("unsupported instruction 0x{:04X}", op));
                }
                if (!branches.empty())
                    throw std::runtime_error("Unclosed SCDA branch");
            }
        };

        int run(lua_State* lua)
        {
            Frame{ lua }.run(checkString(lua, lua_upvalueindex(1)));
            return 0;
        }

        template <class Append>
        void visitBlocks(Bytes bytes, Append append)
        {
            while (!bytes.empty())
            {
                const auto start = bytes;
                auto instruction = next(bytes);
                if (instruction.mOp == 0x1d)
                    continue;
                if (instruction.mOp != 0x10)
                {
                    append(-1, 0, start);
                    break;
                }
                auto header = instruction.mData;
                const auto event = read(header);
                read<std::uint32_t>(header);
                unsigned filter = 0;
                if (header.size() >= 5 && read(header))
                {
                    const auto tag = read<char>(header);
                    if (tag == 'r')
                        filter = read(header);
                    else if (event == 1 && tag == 'n')
                        filter = read<std::uint32_t>(header);
                }
                const auto body = bytes;
                while (true)
                {
                    const auto size = body.size() - bytes.size();
                    if (next(bytes).mOp == 0x11)
                    {
                        append(event, filter, body.substr(0, size));
                        break;
                    }
                }
            }
        }

        int decode(lua_State* lua)
        {
            const auto bytes = checkString(lua, 1);
            lua_newtable(lua);
            int index = 0;
            const auto append = [&](int event, unsigned filter, Bytes body) {
                lua_newtable(lua);
                lua_pushinteger(lua, event);
                lua_setfield(lua, -2, "Event");
                if (event == 1 && filter)
                {
                    lua_pushnumber(lua, filter);
                    lua_setfield(lua, -2, "Filter");
                }
                else if (filter)
                {
                    lua_rawgeti(lua, 2, filter);
                    if (!lua_istable(lua, -1))
                        throw std::runtime_error("Invalid SCDA event filter");
                    lua_getfield(lua, -1, "Id");
                    lua_setfield(lua, -3, "Filter");
                    lua_pop(lua, 1);
                }
                pushString(lua, body);
                setFunction<run>(lua, "Run", 1);
                lua_rawseti(lua, -2, ++index);
            };
            visitBlocks(bytes, append);
            return 1;
        }
    }

    std::vector<EventHeader> eventHeaders(std::string_view bytes)
    {
        std::vector<EventHeader> result;
        try
        {
            visitBlocks(bytes, [&](int event, unsigned filter, Bytes) {
                if (event >= 0 && static_cast<unsigned>(event) < std::size(TES4::events))
                    result.push_back({ TES4::events[event].mName, filter });
            });
        }
        catch (const std::runtime_error&)
        {
            // Leave malformed scripts to the runtime decoder for contextual diagnostics.
            return {};
        }
        return result;
    }

    void pushDecoder(lua_State* lua)
    {
        lua_newtable(lua);
        LuaUtil::Binding::setFunction<decode>(lua, "Decode");
    }
}
