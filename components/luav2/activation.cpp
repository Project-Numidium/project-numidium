#include "activation.hpp"
#include "sessionrules.hpp"

#include "call.hpp"
#include "runtime.hpp"
#include "signal.hpp"
#include "worldbindings.hpp"
#include "datatypes/math.hpp"

#include <components/debug/debuglog.hpp>
#include <luav2/activationrules.hpp>

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    namespace
    {
        constexpr const char* scriptHandler = "Numidium.Activation.ScriptHandler";

        bool runScript(lua_State* state, std::string_view actor, std::string_view target)
        {
            bool consumed = false;
            runProtected(state, [&](lua_State* lua) {
                if (lua_getfield(lua, LUA_REGISTRYINDEX, scriptHandler) == LUA_TFUNCTION)
                {
                    pushString(lua, actor);
                    pushString(lua, target);
                    call(lua, 2, 1);
                    consumed = checkBoolean(lua, -1);
                }
                lua_pop(lua, 1);
            });
            return consumed;
        }

        int registerScriptHandler(lua_State* lua)
        {
            luaL_checktype(lua, 2, LUA_TFUNCTION);
            if (lua_getfield(lua, LUA_REGISTRYINDEX, scriptHandler) != LUA_TNIL)
                throw std::runtime_error("An activation script handler is already registered");
            lua_pushvalue(lua, 2);
            lua_setfield(lua, LUA_REGISTRYINDEX, scriptHandler);
            return 0;
        }
    }

    void ActivationService::registerServer(Runtime& runtime, WorldBindings& view)
    {
        mView = &view;
        runtime.registerService(Role::Server, "ActivationService", [&](lua_State* lua) {
            setFunction<registerScriptHandler>(lua, "RegisterScriptHandler", 0);
            view.mActivated.push(lua);
            lua_setfield(lua, -2, "Activated");
            loadText(lua, sActivationService, "activation.lua");
            call(lua, 0, 1);
            if (const auto* rules = sessionRules(view.world().mRecords))
                rules->pushFunction(lua, "Activation");
            else
                loadText(lua, sTes3Activation, "morrowind/activation.lua");
            call(lua, 0, 3);
            if (!lua_isnil(lua, -1))
            {
                const auto reach = static_cast<float>(checkNumber(lua, -1));
                if (!(reach > 0 && reach <= 1e5f))
                    throw std::invalid_argument("Invalid activation reach");
                view.world().mActivationDistance = reach;
            }
            lua_pop(lua, 1);
            view.world().mDoorSwingSeconds = static_cast<float>(luaL_checknumber(lua, -1));
            lua_pop(lua, 1);
            call(lua, 1, 2);
            mDecide = RegistryRef(lua, -1);
            if (sessionRules(view.world().mRecords))
            {
                view.world().mInterceptPickup = [this](const ObjectPtr& actor, const ObjectPtr& target) {
                    return runScript(mDecide.state(), actor->mState.mId, target->mState.mId);
                };
            }
            lua_pop(lua, 1);
            lua_setfield(lua, -2, "RegisterHandler");
        });
    }

    namespace
    {
        int requestActivation(lua_State* lua)
        {
            auto& pending = *static_cast<std::optional<ActivationIntent>*>(lua_touserdata(lua, lua_upvalueindex(1)));
            const auto target = checkString(lua, 2);
            if (target.empty() || target.size() > 128)
                throw std::invalid_argument("Invalid activation target ID");
            const bool accepted = !pending;
            if (accepted)
                pending = ActivationIntent{ std::string(target),
                    lua_isnoneornil(lua, 3) ? std::nullopt : std::optional(Math::readPoint(lua, 3)) };
            lua_pushboolean(lua, accepted);
            return 1;
        }
    }

    void ActivationService::registerClient(Runtime& runtime, WorldBindings& view)
    {
        runtime.registerService(Role::Client, "ActivationService", [&](lua_State* lua) {
            view.mTravelStarting.push(lua);
            lua_setfield(lua, -2, "TravelStarting");
            view.mActivated.push(lua);
            lua_setfield(lua, -2, "Activated");
            lua_pushlightuserdata(lua, &view.world().mRequestedActivation);
            setFunction<requestActivation>(lua, "Request", 1);
            view.mActivationResolved.push(lua);
            lua_setfield(lua, -2, "Resolved");
        });
    }

    namespace
    {
        void setText(lua_State* lua, const char* key, std::string_view value)
        {
            pushString(lua, value);
            lua_setfield(lua, -2, key);
        }

        ActivationDecision readDecision(lua_State* lua)
        {
            if (lua_type(lua, -1) == LUA_TSTRING)
            {
                const auto decision = checkString(lua, -1);
                if (decision == "Standard")
                    return ActivationDecision::Standard;
                if (decision == "Handled")
                    return ActivationDecision::Handled;
                if (decision == "Reject")
                    return ActivationDecision::Reject;
            }
            throw std::runtime_error("Expected Standard, Handled or Reject");
        }
    }

    ActivationDecision ActivationService::decide(const ActivationContext& request, std::string* action) const
    {
        if (!mView || mView->world().mEvaluating)
            return ActivationDecision::Reject;
        ActivationDecision decision = ActivationDecision::Reject;
        std::string detail;
        try
        {
            // Validated requests may execute a script before the read-only policy
            // check. Consuming a request prevents the normal door or travel action.
            if (runScript(mDecide.state(), request.mActor, request.mTarget))
                return ActivationDecision::Handled;
            WorldEvaluation evaluation(mView->world());
            runProtected(mDecide.state(), [&](lua_State* lua) {
                mDecide.push(lua);
                lua_newtable(lua);
                setText(lua, "ActorId", request.mActor);
                if (!request.mCharacter.empty())
                    setText(lua, "CharacterId", request.mCharacter);
                setText(lua, "TargetId", request.mTarget);
                setText(lua, "TargetType", request.mTargetType);
                setText(lua, "Source", request.mSource);
                mView->push(lua, mView->world().find(request.mTarget));
                lua_setfield(lua, -2, "Target");
                lua_setreadonly(lua, -1, true);
                call(lua, 1, 2);
                if (!lua_isnil(lua, -1))
                    detail = checkString(lua, -1);
                lua_pop(lua, 1);
                decision = readDecision(lua);
            });
        }
        catch (const std::exception& error)
        {
            Log(Debug::Error) << "SERVER rejected activation: " << error.what();
            return ActivationDecision::Reject;
        }
        if (decision == ActivationDecision::Reject)
            mView->reportActivationRejection(mView->world().find(request.mTarget), detail);
        if (action && (decision != ActivationDecision::Reject || sessionRules(mView->world().mRecords)))
            *action = std::move(detail);
        return decision;
    }

    void WorldBindings::reportActivationRejection(const ObjectPtr& target, std::string_view reason)
    {
        // Rule evaluation is read-only. Dispatch explicit feedback only after leaving that scope.
        if (!target || !target->mValid || reason.empty() || world().mEvaluating)
            return;
        mActivationRejected.emitArguments([&](lua_State* lua) {
            push(lua, target);
            pushString(lua, reason);
            return 2;
        });
    }

    void WorldBindings::dispatchActivation(const ActivationEvent& event)
    {
        mActivated.emit([&](lua_State* lua) {
            lua_newtable(lua);
            setText(lua, "TargetId", event.mTarget);
            setText(lua, "TargetType", className(event.mKind));
            if (!event.mActor.empty())
                setText(lua, "ActorId", event.mActor);
            setText(lua, "Action", event.mAction);
            Math::push(lua, Math::vector3(event.mPosition));
            lua_setfield(lua, -2, "Position");
            push(lua, world().record(event.mRecord));
            lua_setfield(lua, -2, "Record");
            lua_setreadonly(lua, -1, true);
        });
    }

    void WorldBindings::resolveActivation(
        std::string_view target, ActivationDecision decision, ActivationFailure failure)
    {
        mActivationResolved.emit([&](lua_State* lua) {
            lua_newtable(lua);
            setText(lua, "TargetId", target);
            const char* result = "Rejected";
            if (decision == ActivationDecision::Standard)
                result = "Applied";
            else if (decision == ActivationDecision::Handled)
                result = "Handled";
            setText(lua, "Result", result);
            if (failure != ActivationFailure::None)
                setText(lua, "Reason", failureName(failure));
            lua_setreadonly(lua, -1, true);
        });
    }
}
