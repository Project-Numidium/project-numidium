#ifndef NUMIDIUM_MWLUAV2_CLIENT_HPP
#define NUMIDIUM_MWLUAV2_CLIENT_HPP

#include <components/loadinglistener/loadinglistener.hpp>
#include <components/luav2/runtime.hpp>
#include <components/physics/query.hpp>

#include <optional>

#include "classes/services/cameraservice.hpp"
#include "classes/services/networkservice.hpp"
#include "classes/services/playercontrolservice.hpp"

namespace Misc
{
    struct Performance;
}

namespace MyGUIPlatform
{
    class UiPresenter;
}

namespace Render
{
    struct LightingProfile;
}

namespace MWBase
{
    class World;
}

namespace MWGui
{
    class LoadingScreen;
}

namespace LuaV2
{
    class ActorPresentation;
    class LoadingService;
    class ShaderService;

    class Client
    {
    public:
        Client(const VFS::Manager& vfs, const std::filesystem::path& resources, const std::vector<std::string>& content,
            MyGUIPlatform::UiPresenter& presenter);
        ~Client();

        Render::LightingProfile* lightingProfile() { return mLightingProfile; }
        ShaderService* shaders() { return mShaders.get(); }
        Misc::Performance& performance() { return mPerformance; }
        Runtime& runtime() { return mRuntime; }
        Physics::Cast& cast() { return mCast; }
        ClientRaycast& raycast() { return mRaycast; }
        CameraService& camera() { return mCamera; }
        NetworkService& network() { return mNetwork; }
        PlayerControlService& controls() { return mControls; }
        UiRuntime& ui() { return mUi; }
        void initialize(
            const Files::Collections& files, const std::filesystem::path& userData, MWGui::LoadingScreen& screen,
            bool skipMenu);
        void prepareContent(MWBase::World& world);
        LoadingService& loading() { return *mLoading; }
        void contentLoaded();
        void engineReady();
        void endWorldUi();
        void finishWorldLoading();
        void startWorldUi(std::shared_ptr<World> replica, const std::string& character,
            std::function<MWWorld::Ptr(const ObjectState&)> resolve,
            const std::shared_ptr<ActorPresentation>& presentation);
        void dispatchInput();
        void updateNetwork(float dt);
        MWWorld::Ptr updateFocusObject();
        void preRender(float dt, const MWWorld::Ptr& focus);

    private:
        Misc::Performance& mPerformance;
        Render::LightingProfile* mLightingProfile = nullptr;
        std::unique_ptr<ShaderService> mShaders;
        const VFS::Manager& mVfs;
        std::filesystem::path mResources;
        std::shared_ptr<const Bundle> mScripts;
        Runtime mRuntime;
        Physics::Cast mCast;
        ClientRaycast mRaycast;
        NetworkService mNetwork;
        PlayerControlService mControls;
        CameraService mCamera;
        UiRuntime mUi;
        std::weak_ptr<ActorPresentation> mPresentation;
        std::unique_ptr<LoadingService> mLoading;
        MWGui::LoadingScreen* mLoadingScreen = nullptr;
        std::optional<Loading::ScopedLoad> mWorldLoad;
        std::vector<std::unique_ptr<Runtime>> mApplications;
    };
}

#endif
