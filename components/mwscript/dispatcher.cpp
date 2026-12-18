#include "context.hpp"

#include <components/interpreter/installopcodes.hpp>
#include <components/luav2/call.hpp>

#include <cmath>

namespace MWScriptServer
{
    using namespace LuaUtil::Binding;

    namespace
    {
        struct Adapter final : Interpreter::Opcode0, Interpreter::Opcode1
        {
            explicit Adapter(Opcode opcode)
                : mOpcode(std::move(opcode))
            {
            }

            void execute(Interpreter::Runtime& stack) override { execute(stack, 0); }

            void execute(Interpreter::Runtime& stack, unsigned optional) override
            {
                auto& frame = static_cast<Invocation&>(stack.getContext());
                frame.mEngine.dispatch(stack, mOpcode, optional);
            }

            Opcode mOpcode;
        };
    }

    void Runtime::installOpcodes()
    {
        Interpreter::installOpcodes(mInterpreter);
        std::map<int, std::string> canonical;
        mExtensions.visitOpcodes([&](const std::string& name, const auto& spec, char result) {
            auto [it, added] = canonical.emplace(spec.mCode, name);
            mAliases[name] = it->second;
            mReturns[name] = result;
            if (!added)
                return;

            for (bool direct : { false, true })
            {
                const int code = direct ? spec.mCodeExplicit : spec.mCode;
                if (code < 0)
                    continue;
                mOperations.emplace(std::pair{ int(spec.mSegment), code }, name);
                Opcode op{ name, spec.mArguments, result, direct };
                if (spec.mSegment == 5)
                    mInterpreter.installSegment5<Adapter>(code, op);
                else
                    mInterpreter.installSegment3<Adapter>(code, op);
            }
        });
    }

    void Runtime::dispatch(Interpreter::Runtime& stack, const Opcode& opcode, unsigned optional)
    {
        auto& frame = static_cast<Invocation&>(stack.getContext());
        if (opcode.mName == "onactivate")
            frame.mActivationChecked = true;
        frame.mTarget = frame.mOwner;
        frame.mReference = recordId(frame.mOwner);
        if (opcode.mExplicit)
        {
            frame.mReference = lower(stack.getStringLiteral(stack[0].mInteger));
            stack.pop();
            frame.mTarget = find(frame.mPlayer, frame.mReference);
        }

        auto handler = mHandlers.find(opcode.mName);
        if (handler == mHandlers.end())
            throw std::runtime_error("Unhandled operation " + opcode.mName);

        LuaV2::runProtected(handler->second.state(), [&](lua_State* lua) {
            handler->second.push(lua);
            ++mGeneration;
            pushContext(lua, frame);
            int count = 1;
            bool required = true;
            for (char type : opcode.mArguments)
            {
                if (type == '/')
                {
                    required = false;
                    continue;
                }
                if (type == 'x' || type == 'X' || type == 'z' || type == 'j')
                    continue;
                if (!required && !optional)
                    break;
                if (!required)
                    --optional;
                if (type == 'S' || type == 'c')
                    pushString(lua, stack.getStringLiteral(stack[0].mInteger));
                else if (type == 'f')
                    lua_pushnumber(lua, stack[0].mFloat);
                else if (type == 'l' || type == 's')
                    lua_pushinteger(lua, stack[0].mInteger);
                else
                    throw std::runtime_error("Unsupported signature for " + opcode.mName);
                stack.pop();
                ++count;
            }
            const bool returns = opcode.mReturn != ' ';
            call(lua, count, returns ? 1 : 0);
            if (returns)
            {
                const double value = lua_isboolean(lua, -1) ? lua_toboolean(lua, -1) : checkNumber(lua, -1);
                if (!std::isfinite(value))
                    throw std::runtime_error("Non-finite result for " + opcode.mName);
                if (opcode.mReturn == 'f')
                    stack.push(static_cast<float>(value));
                else
                    stack.push(lua_isboolean(lua, -1) ? int(value) : checkInteger<int>(lua, -1));
            }
        });
    }
}
