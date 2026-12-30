#ifndef NUMIDIUM_MWLUAV2_PLAYERCONTROLSERVICE_HPP
#define NUMIDIUM_MWLUAV2_PLAYERCONTROLSERVICE_HPP

#include <components/luav2/movement.hpp>
#include <components/luav2/signal.hpp>

#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <set>

namespace LuaV2
{
    class WorldBindings;

    struct CameraPreferences
    {
        float mMaxDistance = 800;
        bool mViewOverShoulder = false;
        float mShoulderOffsetX = 30;
        float mShoulderOffsetY = -10;
        bool mAutoSwitchShoulder = false;
        float mZoomOutWhenMoveCoef = 20;
        bool mPreviewIfStandStill = false;
        bool mDeferredPreviewRotation = false;
        bool mIgnoreNC = false;
        bool mMove360 = false;
        float mMove360TurnSpeed = 5;
        bool mSlowViewChange = false;
        bool mPovAutoSwitch = false;
        bool mHeadBobbingEnabled = false;
        float mStep = 90;
        float mHeight = 3;
        float mRoll = 0.2f;
    };

    struct ControlActions
    {
        std::string mStance;
        std::string mWindow;
        bool mBlocking = false;
        bool mUse = false;
        bool mUsePressed = false;
        std::string mAttackType;
    };

    struct ControlState
    {
        std::set<std::string, std::less<>> mAlternateHeld;
        std::set<std::string, std::less<>> mAlternatePressed;
        void readInput(std::span<const int> presses);
        bool mPrivate = false;
        bool mUiEnabled = false;
        bool mMagicEnabled = false;
        bool mFightingEnabled = false;
        bool mCharacterReady = false;
        bool mWerewolf = false;
        std::string_view mStance;
        std::string_view mWindow;
        CameraPreferences mCamera;
        float mDeltaTime = 0;
        float mCurrentSpeed = 0;
        float mYaw = 0;
        float mPitch = 0;
        float mVanityDelay = 0;
        float mZoomDelta = 0;
        bool mDead = false;
        bool mInventoryEnabled = false;
        bool mViewEnabled = false;
        bool mVanityEnabled = false;
        bool mIdle = false;
        bool mInStance = false;
        bool mCameraEnabled = false;
        bool mEnabled = false;
        bool mSneaking = false;
        bool mAlwaysRun = false;
        bool mThirdPerson = false;
        bool mToggleSneak = false;
        bool mSmoothMovement = true;
        bool mGrounded = true;
        bool mSwimming = false;
        float mWalkSpeed = 0;
        float mRunSpeed = 0;
        unsigned mSession = 0;
    };

    class PlayerControlService
    {
    public:
        void registerService(lua_State* lua);
        static void registerWorldService(lua_State* lua, WorldBindings& view, RuntimeSignal& step);
        std::optional<Movement> sample(const ControlState& state, std::span<const int> presses,
            RuntimeSignal* worldInput = nullptr);
        bool wasPressed(int id) const;
        bool alternateHeld(std::string_view name) const;
        bool alternatePressed(std::string_view name) const;
        struct Action
        {
            struct Binding
            {
                std::string mDefault;
                std::string mValue;
                bool mHeld = false;
            };
            Binding mKeyboard, mController;
            bool mPressed = false;
            bool held() const { return mKeyboard.mHeld || mController.mHeld; }
        };
        std::map<std::string, Action, std::less<>> mProfile;
        std::filesystem::path mBindingFile;
        void observeAction(std::string_view token, bool down);
        void releaseActions();
        const auto& actions() const { return mActions; }

    private:
        static int requestActions(lua_State* lua);
        std::optional<ControlActions> mActions;
        static int requestMovement(lua_State* lua);
        RuntimeSignal mInputStep;
        std::span<const int> mPresses;
        const ControlState* mState = nullptr;
        std::optional<Movement> mRequest;
        bool mSampling = false;
    };
}

#endif
