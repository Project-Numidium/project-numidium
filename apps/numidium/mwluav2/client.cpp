#include "client.hpp"
#include "classes/services/shaderservice.hpp"
#include "actorpresentation.hpp"
#include "classes/animator.hpp"
#include <components/luav2/activation.hpp>
#include <components/luav2/simulation.hpp>
#include <components/misc/performance.hpp>
#include <components/myguiplatform/uipresenter.hpp>
#include <components/misc/vector.hpp>

#include <MyGUI_RenderManager.h>

#include <components/debug/debuglog.hpp>
#include <components/luav2/bundle.hpp>
#include <components/luav2/world.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/vfs/manager.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/world.hpp"
#include "../mwphysics/raycasting.hpp"
#include "../mwrender/worldpresenter.hpp"
#include "../mwrender/renderingmanager.hpp"
#include "../mwrender/texturereport.hpp"
#include "../mwworld/cellstore.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/worldmodel.hpp"
#include "../mwworld/worldimp.hpp"
#include <components/luav2/worldbindings.hpp>
#include <components/luav2/datatypes/math.hpp>
#include "../mwbase/windowmanager.hpp"
#include "../mwgui/loadingscreen.hpp"
#include "bindings.hpp"
#include "classes/services/soundservice.hpp"
#include "contentpreparation.hpp"
#include "classes/services/loadingservice.hpp"
#include "classes/widget.hpp"

namespace LuaV2
{
    namespace
    {
        int pushRenderInfo(lua_State* lua, const MWWorld::Ptr& ptr, const VFS::Manager& vfs)
        {
            if (ptr.isEmpty() || !ptr.isInCell())
                return 0;
            const auto& world = *MWBase::Environment::get().getWorld();
            const auto& cell = *ptr.getCell();
            const auto ref = ptr.getCellRef().getRefNum();
            const auto& content = world.getContentFiles();
            const auto text = [&](const char* key, std::string_view value) {
                LuaUtil::Binding::pushString(lua, value);
                lua_setfield(lua, -2, key);
            };
            lua_newtable(lua);
            if (ref.hasContentFile() && static_cast<std::size_t>(ref.mContentFile) < content.size())
            {
                text("ContentFile", content[ref.mContentFile]);
                lua_pushinteger(lua, ref.mContentFile);
                lua_setfield(lua, -2, "ContentIndex");
            }
            lua_pushnumber(lua, ref.mIndex);
            lua_setfield(lua, -2, "ReferenceIndex");
            text("RecordId", ptr.getCellRef().getRefId().serializeText());
            text("Cell", world.getCellName(&cell));
            if (cell.isExterior())
            {
                lua_pushinteger(lua, cell.getCell()->getGridX());
                lua_setfield(lua, -2, "GridX");
                lua_pushinteger(lua, cell.getCell()->getGridY());
                lua_setfield(lua, -2, "GridY");
            }
            lua_pushnumber(lua, ptr.getCellRef().getScale());
            lua_setfield(lua, -2, "Scale");
            const auto script = ptr.getClass().getScript(ptr);
            if (!script.empty())
                text("Script", script.serializeText());
            const auto model = Misc::ResourceHelpers::correctActorModelPath(ptr.getClass().getCorrectedModel(ptr), &vfs);
            lua_newtable(lua);
            int index = 0;
            for (const auto& part : MWRender::getModelTextures(ptr, model))
            {
                lua_newtable(lua);
                text("Part", part.mPart);
                text("Path", part.mModel.value());
                text("Source", vfs.getArchive(part.mModel));
                lua_pushboolean(lua, part.mFromTemplate);
                lua_setfield(lua, -2, "FromTemplate");
                lua_newtable(lua);
                int texture = 0;
                for (const auto& [type, path] : part.mTextures)
                {
                    lua_newtable(lua);
                    text("Type", type);
                    text("Path", path);
                    text("Source", path.empty() ? std::string{} : vfs.getArchive(path));
                    lua_rawseti(lua, -2, ++texture);
                }
                lua_setfield(lua, -2, "Textures");
                lua_rawseti(lua, -2, ++index);
            }
            lua_setfield(lua, -2, "Models");
            return 1;
        }

        std::optional<ClientHit> castClientRay(
            const NetworkService& network, const Physics::Query& query, bool ignoreActors, const ObjectFilter& filter)
        {
            if (network.usesReplicaScene())
            {
                const Physics::BodyFilter accepts = [&](std::uint32_t id) {
                    return (!query.mFilter || (*query.mFilter)(id)) && (!filter || filter(std::to_string(id)));
                };
                auto filtered = query;
                filtered.mFilter = &accepts;
                const auto hit = network.sceneCast(filtered);
                if (!hit)
                    return {};
                return ClientHit{ *hit, hit->mBodyId ? std::to_string(*hit->mBodyId) : std::string{} };
            }
            const auto& env = MWBase::Environment::get();
            auto& world = *env.getWorld();
            const Misc::Vec3f from(query.mFrom.mX, query.mFrom.mY, query.mFrom.mZ);
            const Misc::Vec3f to(query.mTo.mX, query.mTo.mY, query.mTo.mZ);
            const auto accepts = [&](const MWWorld::Ptr& ptr) {
                return !filter || filter(network.objectId(ptr));
            };
            MWWorld::Ptr object;
            if (!query.mVisual)
            {
                const int mask = ignoreActors ? MWPhysics::CollisionType_Default & ~MWPhysics::CollisionType_Actor
                                              : MWPhysics::CollisionType_Default;
                const auto player = world.getPlayerPtr();
                auto hit = world.getRayCasting()->castFiltered(query, mask,
                    [&](const MWWorld::Ptr& ptr) { return (ptr.isEmpty() || ptr != player) && accepts(ptr); }, object);
                if (!hit)
                    return {};
                return ClientHit{ *hit, network.objectId(object) };
            }

            auto* renderer = world.getRenderingManager();
            if (!renderer || from == to)
                return {};
            MWRender::RenderingManager::RayFilter visualFilter;
            if (filter)
                visualFilter = accepts;
            const auto hit = renderer->castRay(from, to, true, ignoreActors, false, {}, visualFilter);
            if (!hit.mHit)
                return {};
            object = hit.mHitObject;
            if (object.isEmpty() && hit.mHitRefnum.isSet())
                object = env.getWorldModel()->getPtr(hit.mHitRefnum);
            const auto& point = hit.mHitPointWorld;
            const auto& normal = hit.mHitNormalWorld;
            return ClientHit{ { { point.x(), point.y(), point.z() }, { normal.x(), normal.y(), normal.z() }, hit.mRatio },
                network.objectId(object) };
        }

        std::shared_ptr<const Bundle> readApplicationScripts(
            const std::filesystem::path& resources, const std::vector<std::string>& content)
        {
            // Only bundled entries receive privileged application services.
            const auto manifest = resources / "vfs/client.nscripts";
            auto scripts = std::make_shared<Bundle>();
            scripts->mContentNames = content;
            addDeclarations(*scripts, manifest, readSource(manifest), SourceSet::ClientOnly);
            return scripts;
        }
    }

    Client::Client(const VFS::Manager& vfs, const std::filesystem::path& resources,
        const std::vector<std::string>& content, MyGUIPlatform::UiPresenter& presenter)
        : mPerformance(presenter.mPerformance)
        , mVfs(vfs)
        , mResources(resources)
        , mScripts(readApplicationScripts(resources, content))
        , mRuntime(Role::Client, std::make_shared<Bundle>())
        , mUi(&vfs)
    {
        if (auto* scene = dynamic_cast<MWRender::WorldPresenter*>(&presenter))
        {
            mLightingProfile = &scene->mLightingProfile;
            mShaders = std::make_unique<ShaderService>(vfs, content, scene->mEffectsChain, scene->mEffectMetrics);
        }
        mCast = [this](const Physics::Query& query) {
            if (mNetwork.usesReplicaScene())
                return mNetwork.sceneCast(query);
            return MWBase::Environment::get().getWorld()->getRayCasting()->castWorld(query);
        };
        mRaycast = [this](const Physics::Query& query, bool ignoreActors, const ObjectFilter& filter) {
            return castClientRay(mNetwork, query, ignoreActors, filter);
        };
        mRuntime.registerService(Role::Client, "SoundService", registerSpatialSound);
        mRuntime.start();
    }

    Client::~Client()
    {
        mWorldLoad.reset();
        if (mLoadingScreen)
            mLoadingScreen->setLoadingService(nullptr);
        mApplications.clear();
        mUi.clear();
    }

    void Client::initialize(
        const Files::Collections& files, const std::filesystem::path& userData, MWGui::LoadingScreen& screen,
        bool skipMenu)
    {
        mUi.mUserData = userData;
        mControls.mBindingFile = userData / "action-bindings.txt";
        mUi.mActions = &mControls;
        mNetwork.initialize(files, mScripts->mContentNames, userData, mRuntime, mVfs, mRaycast);
        mLoading = std::make_unique<LoadingService>(mRuntime, mUi, skipMenu);
        mLoadingScreen = &screen;
        screen.setLoadingService(mLoading.get());

        mRuntime.withState([&](lua_State* lua) {
            mUi.registerUiTypes(lua);
            Bindings::registerTypes(lua);
        });
        for (const auto& entry : mScripts->mSources)
        {
            if (entry.mKind != ScriptKind::Client)
                continue;

            auto& scope = *mApplications.emplace_back(std::make_unique<Runtime>(mRuntime, mScripts));
            try
            {
                Bindings::startClient(entry, scope, *this);
            }
            catch (const std::exception& e)
            {
                mApplications.pop_back();
                Log(Debug::Error) << "CLIENT " << entry.mPath << ": " << e.what();
            }
        }
    }

    void Client::prepareContent(MWBase::World& world)
    {
        LuaV2::prepareContent(mRuntime, world);
    }

    void Client::contentLoaded()
    {
        mRuntime.withState([&](lua_State* lua) {
            for (const auto& screen : mUi.mScreens)
                Bindings::contentLoaded(lua, screen);
            for (const auto& screen : mUi.mScreens)
                screen->mContext.mContentLoaded->emit(lua);
        });
    }

    void Client::engineReady()
    {
        mRuntime.withState([&](lua_State* lua) {
            for (const auto& screen : mUi.mScreens)
                Bindings::engineReady(lua, *this, screen);
            for (const auto& screen : mUi.mScreens)
                screen->mContext.mEngineReady->emit(lua);
        });
    }

    void Client::endWorldUi()
    {
        mCamera.setSceneYaw(std::nullopt);
        // Cancelling a prepared scene must preserve the title's input capture.
        if (mNetwork.usesReplicaScene() && !mUi.mWorldScope)
        {
            mUi.mWorldInput.reset();
            mUi.mMultiplayer = false;
            return;
        }
        const bool entered = mUi.mWorldScope != nullptr;
        mUi.endWorld();
        if (mLightingProfile)
        {
            // Application scripts register fixture rules at EngineReady, once per client.
            // Reset the world environment and volumes without dropping those rules on reload.
            Render::LightingProfile next;
            next.mLightOverrides = std::move(mLightingProfile->mLightOverrides);
            *mLightingProfile = std::move(next);
        }
        if (mShaders)
            mShaders->clear();
        if (entered)
            mRuntime.withState([&](lua_State* lua) {
                for (const auto& screen : mUi.mScreens)
                    screen->mContext.mWorldLeft->emit(lua);
            });
    }

    void Client::finishWorldLoading()
    {
        // Restore scene traversal before the first update of the newly attached actors.
        // Waiting until preRender would unmask them after the skeleton update has run.
        mWorldLoad.reset();
    }

    void Client::startWorldUi(std::shared_ptr<World> replica, const std::string& character,
        std::function<MWWorld::Ptr(const ObjectState&)> resolve,
        const std::shared_ptr<ActorPresentation>& presentation)
    {
        finishWorldLoading();
        const auto player = replica->playerFor(character);
        if (!player || mUi.mWorldScope)
            throw std::logic_error("Expected one admitted local player");

        auto scripts = std::make_shared<Bundle>();
        scripts->mContentNames = mScripts->mContentNames;
        const auto manifest = mResources / "vfs/world_ui.nscripts";
        addDeclarations(*scripts, manifest, readSource(manifest), SourceSet::ClientOnly);
        const auto entry = std::ranges::find(scripts->mSources, ScriptKind::Client, &Source::mKind);
        if (entry == scripts->mSources.end())
            return;
        auto scope = std::make_unique<Runtime>(mRuntime, scripts);
        auto& view = scope->bindWorld(replica, player->mState.mId);
        if (resolve)
        {
            view.mPushRenderInfo = [this, resolve](lua_State* lua, const ObjectState& object) {
                return pushRenderInfo(lua, resolve(object), mVfs);
            };
            view.mPushBounds = [resolve = std::move(resolve)](lua_State* lua, const ObjectState& object) {
                const auto ptr = resolve(object);
                if (ptr.isEmpty() || !ptr.isInCell() || !ptr.getRefData().isEnabled())
                    return 0;
                const auto& world = static_cast<MWWorld::World&>(*MWBase::Environment::get().getWorld());
                const auto box = world.getObjectBounds(ptr);
                if (!box.valid())
                    return 0;
                Math::push(lua, Math::Vector3(box.xMin(), box.yMin(), box.zMin()));
                Math::push(lua, Math::Vector3(box.xMax(), box.yMax(), box.zMax()));
                return 2;
            };
        }
        if (mNetwork.usesReplicaScene())
            ActivationService::registerClient(*scope, view);
        else
            scope->registerService(Role::Client, "ActivationService", [&](lua_State* lua) {
                view.mTravelStarting.push(lua);
                lua_setfield(lua, -2, "TravelStarting");
                view.mActivated.push(lua);
                lua_setfield(lua, -2, "Activated");
            });
        mPresentation = presentation;
        if (presentation)
        {
            presentation->attach(*scope, view);
            view.mPushAnimator
                = [presentation](lua_State* lua, const ObjectPtr& actor) { presentation->pushAnimator(lua, actor); };
        }
        else if (mNetwork.usesReplicaScene())
            scope->registerService(Role::Client, "AnimationService",
                [&](lua_State* lua) { registerReplicaAnimation(lua, view); });
        registerSimulation(*scope, view, Role::Client, !mUi.mMultiplayer);
        try
        {
            Bindings::startClient(*entry, *scope, *this, false);
            mUi.mWorldScope = std::move(scope);
            mRuntime.withState([&](lua_State* lua) {
                for (const auto& screen : mUi.mScreens)
                    if (screen->mContext.mWorldEntered)
                        screen->mContext.mWorldEntered->emit(lua);
            });
        }
        catch (const std::exception& error)
        {
            mUi.mInventoryEnabled = false;
            mUi.mDialoguesEnabled = false;
            if (mNetwork.usesReplicaScene())
                throw;
            Log(Debug::Error) << "CLIENT world UI: " << error.what();
        }
    }

    void Client::dispatchInput()
    {
        mRuntime.withState([&](lua_State* lua) { mUi.dispatchInput(lua); });
    }

    void Client::updateNetwork(float dt)
    {
        try
        {
            mRuntime.withState([&](lua_State* lua) { mNetwork.update(lua, dt); });
        }
        catch (const std::exception& e)
        {
            Log(Debug::Error) << "Lua API v2 network update: " << e.what();
        }
    }

    MWWorld::Ptr Client::updateFocusObject()
    {
        auto& world = static_cast<MWWorld::World&>(*MWBase::Environment::get().getWorld());
        if (!mUi.mWorldScope)
            return world.updateFocusObject();

        auto& view = *mUi.mWorldScope->worldBindings();
        const auto player = view.world().find(view.mLocalPlayer);
        const auto actor = player ? view.world().find(player->mState.mActor) : nullptr;
        return world.updateFocusObject([&](const MWWorld::Ptr& focus) {
            if (focus.isEmpty())
                return view.reachBonus(actor);
            const auto target = view.world().find(mNetwork.objectId(focus));
            return target ? view.reachBonus(actor, target) : 0.f;
        });
    }

    void Client::preRender(float dt, const MWWorld::Ptr& focus)
    {
        try
        {
            mRuntime.withState([&](lua_State* lua) {
                if (auto presentation = mPresentation.lock(); presentation && mUi.mWorldScope)
                    presentation->prepareRender();
                if (mUi.mWorldScope)
                {
                    mUi.mWorldScope->dispatchWorldEvents();
                    auto& view = *mUi.mWorldScope->worldBindings();
                    ObjectPtr target;
                    if (!focus.isEmpty())
                    {
                        const auto id = mNetwork.objectId(focus);
                        target = view.world().find(id);
                    }
                    view.setFocus(target);
                }
                {
                    Misc::Performance::Timer timer(&Misc::Performance::Cpu::mScripts);
                    mUi.preRender(lua, dt);
                }
                if (auto presentation = mPresentation.lock(); presentation && mUi.mWorldScope)
                    presentation->render();
            });
        }
        catch (const std::exception& e)
        {
            Log(Debug::Error) << "Lua API v2 UI update: " << e.what();
        }

        // The loading view shares this runtime. Commit it after menu callbacks have
        // returned, including the frame that requested the private world.
        mLoading->flushPendingFinish();
        const auto progress = mNetwork.worldLoadProgress();
        if (!progress)
            mWorldLoad.reset();
        else if (mLoadingScreen)
        {
            if (!mWorldLoad)
                mWorldLoad.emplace(mLoadingScreen);
            mLoadingScreen->updateForFrame(progress->mLabel, progress->mFraction, progress->mFile);
        }
    }
}
