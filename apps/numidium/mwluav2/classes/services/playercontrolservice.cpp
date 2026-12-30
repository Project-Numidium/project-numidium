#include "playercontrolservice.hpp"

#include <components/luav2/movement.hpp>
#include <components/luav2/worldbindings.hpp>

#include <algorithm>

#include "../../../mwbase/environment.hpp"
#include "../../../mwbase/inputmanager.hpp"
#include "../../../mwbase/windowmanager.hpp"
#include "../../../mwbase/world.hpp"
#include "../../../mwinput/actions.hpp"
#include "../../../mwmechanics/creaturestats.hpp"
#include "../../../mwmechanics/npcstats.hpp"
#include "../../../mwworld/class.hpp"
#include "../../../mwworld/datetimemanager.hpp"
#include "../../../mwworld/esmstore.hpp"
#include "../../../mwworld/globals.hpp"
#include <components/esm3/loadgmst.hpp>

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    namespace
    {
        int getFocusObject(lua_State* lua)
        {
            auto& view = *static_cast<WorldBindings*>(lua_touserdata(lua, lua_upvalueindex(1)));
            view.push(lua, view.mFocus);
            return 1;
        }
    }

    void PlayerControlService::registerWorldService(lua_State* lua, WorldBindings& view, RuntimeSignal& step)
    {
        lua_newtable(lua);
        lua_pushlightuserdata(lua, &view);
        setFunction<getFocusObject>(lua, "GetFocusObject", 1);
        step.push(lua);
        lua_setfield(lua, -2, "InputStep");
        view.mFocusChanged.push(lua);
        lua_setfield(lua, -2, "FocusChanged");
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "PlayerControlService");
    }

    void PlayerControlService::registerService(lua_State* lua)
    {
        lua_newtable(lua);
        mInputStep.push(lua);
        lua_setfield(lua, -2, "InputStep");
        lua_pushlightuserdata(lua, this);
        setFunction<requestActions>(lua, "RequestActions", 1);
        lua_pushlightuserdata(lua, this);
        setFunction<requestMovement>(lua, "RequestMovement", 1);
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "PlayerControlService");
    }

    int PlayerControlService::requestActions(lua_State* lua)
    {
        auto& service = *static_cast<PlayerControlService*>(lua_touserdata(lua, lua_upvalueindex(1)));
        if (!service.mSampling || service.mActions)
            throw std::runtime_error("RequestActions is available once per input step");
        luaL_checktype(lua, 2, LUA_TTABLE);
        ControlActions actions;
        lua_rawgetfield(lua, 2, "Blocking");
        if (!lua_isnil(lua, -1))
            actions.mBlocking = checkBoolean(lua, -1);
        lua_rawgetfield(lua, 2, "Use");
        actions.mUse = checkBoolean(lua, -1);
        lua_rawgetfield(lua, 2, "UsePressed");
        if (!lua_isnil(lua, -1))
            actions.mUsePressed = checkBoolean(lua, -1);
        lua_rawgetfield(lua, 2, "AttackType");
        if (!lua_isnil(lua, -1))
        {
            actions.mAttackType = checkString(lua, -1);
            if (actions.mAttackType.size() > 32)
                throw std::invalid_argument("Attack type is too long");
        }
        lua_rawgetfield(lua, 2, "Stance");
        if (!lua_isnil(lua, -1))
            actions.mStance = checkString(lua, -1);
        lua_rawgetfield(lua, 2, "Window");
        if (!lua_isnil(lua, -1))
            actions.mWindow = checkString(lua, -1);
        service.mActions = std::move(actions);
        return 0;
    }

    int PlayerControlService::requestMovement(lua_State* lua)
    {
        auto& service = *static_cast<PlayerControlService*>(lua_touserdata(lua, lua_upvalueindex(1)));
        if (!service.mSampling || service.mRequest)
            throw std::runtime_error("RequestMovement is available once per input step");

        service.mRequest = readMovementRequest(lua);
        return 0;
    }

    void ControlState::readInput(std::span<const int> presses)
    {
        const auto& env = MWBase::Environment::get();
        auto& world = *env.getWorld();
        const auto player = world.getPlayerPtr();
        const auto& cls = player.getClass();
        const auto& stats = cls.getCreatureStats(player);
        auto& input = *env.getInputManager();

        mDeltaTime = env.getFrameDuration();
        mIdle = input.isIdle();
        mCameraEnabled = !world.getTimeManager()->isPaused() && !env.getWindowManager()->isGuiMode()
            && !input.controlsDisabled() && !stats.isDead();
        mInventoryEnabled = env.getWindowManager()->isAllowed(MWGui::GW_Inventory);
        mViewEnabled = input.getControlSwitch("playerviewswitch");
        mVanityEnabled = input.getControlSwitch("vanitymode");
        mInStance = stats.getDrawState() != MWMechanics::DrawState::Nothing;
        if (mPrivate)
        {
            const auto windows = env.getWindowManager();
            mUiEnabled = input.getControlSwitch("playercontrols") && !windows->isUiInputCaptured()
                && !windows->isInteractiveMessageBoxActive();
            mMagicEnabled = input.getControlSwitch("playermagic");
            mFightingEnabled = input.getControlSwitch("playerfighting");
            mCharacterReady = world.getGlobalFloat(MWWorld::Globals::sCharGenState) == -1;
            mWerewolf = cls.getNpcStats(player).isWerewolf();
            mStance = "Nothing";
            if (stats.getDrawState() == MWMechanics::DrawState::Weapon)
                mStance = "Weapon";
            if (stats.getDrawState() == MWMechanics::DrawState::Spell)
                mStance = "Spell";
            switch (windows->getMode())
            {
                case MWGui::GM_None:
                    mWindow = "None";
                    break;
                case MWGui::GM_Inventory:
                    mWindow = "Inventory";
                    break;
                case MWGui::GM_Container:
                    mWindow = "Container";
                    break;
                case MWGui::GM_QuickKeysMenu:
                    mWindow = "QuickKeys";
                    break;
                default:
                    mWindow = "Other";
                    break;
            }
        }
        mCurrentSpeed = cls.getCurrentSpeed(player);
        const auto& position = player.getRefData().getPosition();
        mYaw = position.rot[2];
        mPitch = position.rot[0];
        if (const auto* delay = env.getESMStore()->get<ESM::GameSetting>().search("fVanityDelay"))
            mVanityDelay = delay->mValue.getFloat();
        mZoomDelta
            = 10.f * (std::ranges::count(presses, MWInput::A_ZoomIn) - std::ranges::count(presses, MWInput::A_ZoomOut));
        if (input.actionIsActive(MWInput::A_TogglePOV))
            mZoomDelta += (input.getControllerAxisValue(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)
                              - input.getControllerAxisValue(SDL_GAMEPAD_AXIS_LEFT_TRIGGER))
                * 100 * mDeltaTime;
        mEnabled = mCameraEnabled && input.getControlSwitch("playercontrols") && !stats.isDead()
            && (!stats.isParalyzed() || world.getGodModeState());
        if (mEnabled)
        {
            mGrounded = world.isOnGround(player);
            mSwimming = world.isSwimming(player);
            mWalkSpeed = cls.getWalkSpeed(player);
            mRunSpeed = cls.getRunSpeed(player);
        }

        if (mEnabled
            && (std::ranges::find(presses, MWInput::A_AlwaysRun) != presses.end()
                || mAlternatePressed.contains("AlwaysRun")))
            mAlwaysRun = !mAlwaysRun;
    }

    bool PlayerControlService::alternateHeld(std::string_view name) const
    {
        return mState && mState->mAlternateHeld.contains(name);
    }

    void PlayerControlService::observeAction(std::string_view token, bool down)
    {
        for (auto& [id, action] : mProfile)
        {
            for (auto* binding : { &action.mKeyboard, &action.mController })
            {
                if (binding->mValue != token)
                    continue;
                action.mPressed |= down && !action.held();
                binding->mHeld = down;
            }
        }
    }

    void PlayerControlService::releaseActions()
    {
        for (auto& [id, action] : mProfile)
            action.mPressed = action.mKeyboard.mHeld = action.mController.mHeld = false;
    }

    bool PlayerControlService::alternatePressed(std::string_view name) const
    {
        return mState && mState->mAlternatePressed.contains(name);
    }

    bool PlayerControlService::wasPressed(int id) const
    {
        return std::ranges::find(mPresses, id) != mPresses.end();
    }

    std::optional<Movement> PlayerControlService::sample(const ControlState& state, std::span<const int> presses,
            RuntimeSignal* worldInput)
    {
        mRequest.reset();
        mActions.reset();
        mPresses = presses;
        mState = &state;
        mSampling = true;
        const auto pushState = [&](lua_State* lua) {
            const auto flag = [&](const char* name, bool value) {
                lua_pushboolean(lua, value);
                lua_setfield(lua, -2, name);
            };
            const auto number = [&](const char* name, float value) {
                lua_pushnumber(lua, value);
                lua_setfield(lua, -2, name);
            };
            lua_createtable(lua, 0, 22);
            lua_createtable(lua, 0, 17);
            number("MaxDistance", state.mCamera.mMaxDistance);
            flag("ViewOverShoulder", state.mCamera.mViewOverShoulder);
            number("ShoulderOffsetX", state.mCamera.mShoulderOffsetX);
            number("ShoulderOffsetY", state.mCamera.mShoulderOffsetY);
            flag("AutoSwitchShoulder", state.mCamera.mAutoSwitchShoulder);
            number("ZoomOutWhenMoveCoef", state.mCamera.mZoomOutWhenMoveCoef);
            flag("PreviewIfStandStill", state.mCamera.mPreviewIfStandStill);
            flag("DeferredPreviewRotation", state.mCamera.mDeferredPreviewRotation);
            flag("IgnoreNC", state.mCamera.mIgnoreNC);
            flag("Move360", state.mCamera.mMove360);
            number("Move360TurnSpeed", state.mCamera.mMove360TurnSpeed);
            flag("SlowViewChange", state.mCamera.mSlowViewChange);
            flag("PovAutoSwitch", state.mCamera.mPovAutoSwitch);
            flag("HeadBobbingEnabled", state.mCamera.mHeadBobbingEnabled);
            number("Step", state.mCamera.mStep);
            number("Height", state.mCamera.mHeight);
            number("Roll", state.mCamera.mRoll);
            lua_setreadonly(lua, -1, true);
            lua_setfield(lua, -2, "CameraSettings");
            number("DeltaTime", state.mDeltaTime);
            number("CurrentSpeed", state.mCurrentSpeed);
            number("Yaw", state.mYaw);
            number("Pitch", state.mPitch);
            number("VanityDelay", state.mVanityDelay);
            number("ZoomDelta", state.mZoomDelta);
            flag("Dead", state.mDead);
            flag("InventoryEnabled", state.mInventoryEnabled);
            flag("FightingEnabled", state.mFightingEnabled);
            flag("ViewEnabled", state.mViewEnabled);
            flag("VanityEnabled", state.mVanityEnabled);
            flag("Idle", state.mIdle);
            flag("InStance", state.mInStance);
            flag("CameraEnabled", state.mCameraEnabled);
            pushString(lua, state.mStance);
            lua_setfield(lua, -2, "Stance");
            flag("Private", state.mPrivate);
            if (state.mPrivate)
            {
                flag("UiEnabled", state.mUiEnabled);
                flag("MagicEnabled", state.mMagicEnabled);
                flag("CharacterReady", state.mCharacterReady);
                flag("Werewolf", state.mWerewolf);
                pushString(lua, state.mWindow);
                lua_setfield(lua, -2, "Window");
            }
            flag("Enabled", state.mEnabled);
            flag("Sneaking", state.mSneaking);
            flag("AlwaysRun", state.mAlwaysRun);
            flag("ThirdPerson", state.mThirdPerson);
            flag("ToggleSneak", state.mToggleSneak);
            flag("SmoothControllerMovement", state.mSmoothMovement);
            flag("Grounded", state.mGrounded);
            flag("Swimming", state.mSwimming);
            lua_pushnumber(lua, state.mWalkSpeed);
            lua_setfield(lua, -2, "WalkSpeed");
            lua_pushnumber(lua, state.mRunSpeed);
            lua_setfield(lua, -2, "RunSpeed");
            lua_pushnumber(lua, state.mSession);
            lua_setfield(lua, -2, "Session");
            lua_setreadonly(lua, -1, true);
        };
        mInputStep.emit(pushState);
        if (worldInput)
            worldInput->emit(pushState);
        mState = nullptr;
        mSampling = false;
        mPresses = {};
        for (auto& [id, action] : mProfile)
            action.mPressed = false;
        return mRequest;
    }
}
