#include "renderingmanager.hpp"
#include "../mwworld/worldmodel.hpp"
#include "worldscene.hpp"
#include <components/misc/bounds.hpp>
#include <components/misc/rotation.hpp>
#include <components/render/hierarchy.hpp>
#include <components/sceneutil/frameloop.hpp>
#include <glm/trigonometric.hpp>

#include <cstdlib>
#include <sstream>


#include <components/misc/convert.hpp>
#include <glm/matrix.hpp>

#include <components/myguiplatform/uipresenter.hpp>

#include <components/debug/debuglog.hpp>

#include <components/resource/imagemanager.hpp>
#include <components/resource/keyframemanager.hpp>
#include <components/resource/niffilemanager.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/resource/scenemanager.hpp>
#include <components/resource/scenemodel.hpp>

#include <components/settings/values.hpp>

#include <components/sceneutil/packedcolor.hpp>
#include <components/sceneutil/placement.hpp>
#include <components/sceneutil/workqueue.hpp>

#include <components/misc/constants.hpp>

#include <components/terrain/quadtreeworld.hpp>

#include <components/esm3/loadcell.hpp>
#include <components/esm4/loadcell.hpp>

#include <components/detournavigator/navigator.hpp>
#include <components/detournavigator/navmeshcacheitem.hpp>

#include "../mwmechanics/creaturestats.hpp"
#include "../mwmechanics/drawstate.hpp"
#include "../mwworld/cellstore.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/groundcoverstore.hpp"
#include "../mwworld/scene.hpp"
#include "../mwworld/weather.hpp"

#include "../mwgui/postprocessorhud.hpp"

#include "../mwmechanics/actorutil.hpp"

#include "../mwbase/environment.hpp"
#include "../mwbase/windowmanager.hpp"
#include "../mwbase/world.hpp"

#include "actorspaths.hpp"
#include "camera.hpp"
#include "characterpreview.hpp"
#include "effectmanager.hpp"
#include "fogmanager.hpp"
#include "groundcover.hpp"
#include "localmap.hpp"
#include "navmesh.hpp"
#include "npcanimation.hpp"
#include "objectpaging.hpp"
#include "pathgrid.hpp"
#include "postprocessor.hpp"
#include "recastmesh.hpp"
#include "screenshotmanager.hpp"
#include "sky.hpp"
#include "terrainstorage.hpp"
#include "vismask.hpp"
#include "water.hpp"

namespace MWRender
{
    class PreloadCommonAssetsWorkItem : public SceneUtil::WorkItem
    {
    public:
        PreloadCommonAssetsWorkItem(Resource::ResourceSystem* resourceSystem)
            : mResourceSystem(resourceSystem)
        {
        }

        void doWork() override
        {
            try
            {
                for (const auto& path : mModels)
                    mResourceSystem->getSceneManager()->getSceneModel(path);
                for (const VFS::Path::Normalized& v : mTextures)
                    mResourceSystem->getImageManager()->getImage(v);
                for (const VFS::Path::Normalized& v : mKeyframes)
                    mResourceSystem->getKeyframeManager()->get(v);
            }
            catch (const std::exception& e)
            {
                Log(Debug::Warning) << "Failed to preload common assets: " << e.what();
            }
        }

        std::vector<VFS::Path::Normalized> mModels;
        std::vector<VFS::Path::Normalized> mTextures;
        std::vector<VFS::Path::Normalized> mKeyframes;

    private:
        Resource::ResourceSystem* mResourceSystem;
    };

    RenderingManager::RenderingManager(SceneUtil::FrameLoop* viewer, std::shared_ptr<Render::DebugOverlay> rootNode,
        Resource::ResourceSystem* resourceSystem, const std::shared_ptr<SceneUtil::WorkQueue>& workQueue,
        DetourNavigator::Navigator& navigator, const MWWorld::GroundcoverStore& groundcoverStore,
        SceneUtil::UnrefQueue& unrefQueue)
        : mViewer(viewer)
        , mDebugOverlay(rootNode)
        , mResourceSystem(resourceSystem)
        , mWorkQueue(workQueue)
        , mNavigator(navigator)
        , mDistantTerrain(Settings::terrain().mDistantTerrain)
        , mPageObjects(Settings::terrain().mObjectPaging)
        , mPageActiveGrid(Settings::terrain().mObjectPagingActiveGrid)
        , mPagingMinSize(Settings::terrain().mObjectPagingMinSize)
        , mNightEyeFactor(0.f)
        // CPU-side. See issue: #6072
        , mNearClip(Settings::camera().mNearClip)
        , mViewDistance(Settings::camera().mViewingDistance)
        , mFieldOfViewOverridden(false)
        , mFieldOfViewOverride(0.f)
        , mFieldOfView(Settings::camera().mFieldOfView)
        , mGroundCoverStore(groundcoverStore)
    {
        mNavMesh = std::make_unique<NavMesh>(mDebugOverlay, mWorkQueue, Settings::navigator().mEnableNavMeshRender,
            Settings::navigator().mNavMeshRenderMode);
        mActorsPaths = std::make_unique<ActorsPaths>(mDebugOverlay, Settings::navigator().mEnableAgentsPathsRender);
        mRecastMesh = std::make_unique<RecastMesh>(mDebugOverlay, Settings::navigator().mEnableRecastMeshRender);
        mPathgrid = std::make_unique<Pathgrid>(mDebugOverlay);

        mObjects = std::make_unique<Objects>(mResourceSystem, unrefQueue);
        if (auto* presenter = dynamic_cast<InteriorPresenter*>(mViewer->presenter()))
            mObjects->setWorldScene(std::make_unique<WorldScene>(*presenter, *mResourceSystem));

        mEffectManager = std::make_unique<EffectManager>(mResourceSystem);

        const std::string& normalMapPattern = Settings::shaders().mNormalMapPattern;
        const std::string& heightMapPattern = Settings::shaders().mNormalHeightMapPattern;
        const std::string& specularMapPattern = Settings::shaders().mTerrainSpecularMapPattern;
        const bool useTerrainNormalMaps = Settings::shaders().mAutoUseTerrainNormalMaps;
        const bool useTerrainSpecularMaps = Settings::shaders().mAutoUseTerrainSpecularMaps;

        mTerrainStorage = std::make_unique<TerrainStorage>(mResourceSystem, normalMapPattern, heightMapPattern,
            useTerrainNormalMaps, specularMapPattern, useTerrainSpecularMaps);

        WorldspaceChunkMgr& chunkMgr = getWorldspaceChunkMgr(ESM::Cell::sDefaultWorldspaceId);
        mTerrain = chunkMgr.mTerrain.get();
        mObjectPaging = chunkMgr.mObjectPaging.get();

        mPostProcessor = std::make_unique<PostProcessor>(*resourceSystem, mViewer->width(), mViewer->height());

        // water goes after terrain for correct waterculling order
        mWater = std::make_unique<Water>(*resourceSystem);

        mCamera = std::make_unique<Camera>();

        mScreenshotManager = std::make_unique<ScreenshotManager>(viewer);

        mFog = std::make_unique<FogManager>();

        mSky = std::make_unique<SkyManager>(resourceSystem->getSceneManager());

        auto mask = ~(Mask_UpdateVisitor | Mask_SimpleWater);
        MWBase::Environment::get().getWindowManager()->setCullMask(mask);
        updateProjectionMatrix();
    }

    RenderingManager::~RenderingManager()
    {
        // let background loading thread finish before we delete anything else
        mWorkQueue = nullptr;
    }

    MWRender::Objects& RenderingManager::getObjects()
    {
        return *mObjects.get();
    }

    Resource::ResourceSystem* RenderingManager::getResourceSystem()
    {
        return mResourceSystem;
    }

    void RenderingManager::updatePreview(PreviewScene& scene, const ViewSettings& settings, double time)
    {
        scene.configure(settings, time);
        updatePreview(scene);
    }

    void RenderingManager::updatePreview(PreviewScene& scene)
    {
        scene.updateIfDirty(mViewer->time());
    }

    std::unique_ptr<PreviewScene> RenderingManager::createPreviewScene(int width, int height, const MWWorld::Ptr& actor)
    {
        if (!actor.isEmpty())
            return std::make_unique<InventoryPreview>(mResourceSystem, actor, width, height);
        return std::make_unique<PreviewScene>(mResourceSystem, width, height);
    }

    std::unique_ptr<InventoryPreview> RenderingManager::createInventoryPreview(const MWWorld::Ptr& character)
    {
        return std::make_unique<InventoryPreview>(mResourceSystem, character);
    }

    std::unique_ptr<RaceSelectionPreview> RenderingManager::createRaceSelectionPreview()
    {
        return std::make_unique<RaceSelectionPreview>(mResourceSystem);
    }

    std::unique_ptr<LocalMap> RenderingManager::createLocalMap()
    {
        auto* presenter = mViewer->presenter();
        auto bounds = [this](const MWWorld::CellStore* cell) {
            Misc::Boundsf result;
            constexpr unsigned mask = Mask_Scene | Mask_Terrain | Mask_Object | Mask_Static | Mask_Billboard;
            mObjects->visit([&](const MWWorld::Ptr& ptr) {
                if (ptr.getCell() == cell)
                    if (const auto* placement = ptr.getRefData().getBaseNode())
                        result.expandBy(placement->bounds(mask));
            });
            if (cell->isExterior())
            {
                const auto record = cell->getCell();
                const Misc::Vec2f center(record->getGridX() + .5f, record->getGridY() + .5f);
                float low = 0, high = 0;
                mTerrainStorage->getMinMaxHeights(1.f, center, record->getWorldSpace(), low, high);
                result.expandBy(Misc::Vec3f(0, 0, low));
                result.expandBy(Misc::Vec3f(0, 0, high));
            }
            return result;
        };
        return std::make_unique<LocalMap>(std::move(bounds), dynamic_cast<MapCapture&>(*presenter));
    }

    const std::shared_ptr<SceneUtil::WorkQueue>& RenderingManager::getWorkQueue() const
    {
        return mWorkQueue;
    }

    Terrain::World* RenderingManager::getTerrain()
    {
        return mTerrain;
    }

    void RenderingManager::preloadCommonAssets(const MWWorld::WeatherStore& weathers)
    {
        auto workItem = std::make_shared<PreloadCommonAssetsWorkItem>(mResourceSystem);
        for (const MWWorld::Weather* weather : weathers)
        {
            if (!weather->mParticleEffect.empty())
                workItem->mModels.push_back(weather->mParticleEffect);
        }
        mSky->listAssetsToPreload(workItem->mModels, workItem->mTextures);
        mWater->listAssetsToPreload(workItem->mTextures);

        workItem->mModels.push_back(Settings::models().mXbaseanim);
        workItem->mModels.push_back(Settings::models().mXbaseanim1st);
        workItem->mModels.push_back(Settings::models().mXbaseanimfemale);
        workItem->mModels.push_back(Settings::models().mXargonianswimkna);

        workItem->mKeyframes.push_back(Settings::models().mXbaseanimkf);
        workItem->mKeyframes.push_back(Settings::models().mXbaseanim1stkf);
        workItem->mKeyframes.push_back(Settings::models().mXbaseanimfemalekf);
        workItem->mKeyframes.push_back(Settings::models().mXargonianswimknakf);

        workItem->mTextures.emplace_back("textures/_land_default.dds");

        mWorkQueue->addWorkItem(std::move(workItem));
    }

    double RenderingManager::getReferenceTime() const
    {
        return mViewer->time().mReference;
    }

    double RenderingManager::getElapsedFrameTime() const
    {
        return Misc::secondsBetween(mViewer->getStartTick(), Misc::FrameClock::now()) - getReferenceTime();
    }

    void RenderingManager::setNightEyeFactor(float factor)
    {
        if (factor != mNightEyeFactor)
        {
            mNightEyeFactor = factor;
            updateAmbient();
        }
    }

    void RenderingManager::setAmbientColour(const Misc::Vec4f& colour)
    {
        mAmbientColor = colour;
        updateAmbient();
    }

    int RenderingManager::skyGetMasserPhase() const
    {
        return mSky->getMasserPhase();
    }

    int RenderingManager::skyGetSecundaPhase() const
    {
        return mSky->getSecundaPhase();
    }

    void RenderingManager::skySetMoonColour(bool red)
    {
        mSky->setMoonColour(red);
    }

    void RenderingManager::configureAmbient(const MWWorld::Cell& cell)
    {
        bool isInterior = !cell.isExterior() && !cell.isQuasiExterior();
        const bool needsAdjusting
            = isInterior && (!Settings::shaders().mClassicFalloff || Settings::shaders().mClusteredLighting);

        Misc::Vec4f ambient = SceneUtil::colourFromRGB(cell.getMood().mAmbiantColor);

        if (needsAdjusting)
        {
            constexpr float pR = 0.2126f;
            constexpr float pG = 0.7152f;
            constexpr float pB = 0.0722f;

            // we already work in linear RGB so no conversions are needed for the luminosity function
            float relativeLuminance = pR * ambient.r() + pG * ambient.g() + pB * ambient.b();
            const float minimumAmbientLuminance = Settings::shaders().mMinimumInteriorBrightness;
            if (relativeLuminance < minimumAmbientLuminance)
            {
                // brighten ambient so it reaches the minimum threshold but no more, we want to mess with content data
                // as least we can
                if (ambient.r() == 0.f && ambient.g() == 0.f && ambient.b() == 0.f)
                    ambient = Misc::Vec4f(
                        minimumAmbientLuminance, minimumAmbientLuminance, minimumAmbientLuminance, ambient.a());
                else
                    ambient *= minimumAmbientLuminance / relativeLuminance;
            }
        }

        setAmbientColour(ambient);

        Misc::Vec4f diffuse = SceneUtil::colourFromRGB(cell.getMood().mDirectionalColor);

        setSunColour(diffuse, diffuse, 0.f);
        // This is total nonsense but it's what Morrowind uses
        static const Misc::Vec4f interiorSunPos = Misc::Vec4f(-1.f, glm::radians(45.f), glm::radians(45.f), 0.f);
        mSunDirection = interiorSunPos;
    }

    void RenderingManager::setSunColour(const Misc::Vec4f& diffuse, const Misc::Vec4f& specular, float sunVis)
    {
        mSunDiffuse = diffuse;
        mSunSpecular = { specular.x(), specular.y(), specular.z(), specular.w() * sunVis };
    }

    const Misc::Vec4f& RenderingManager::getSunLightPosition() const
    {
        return mSunDirection;
    }

    void RenderingManager::setSunDirection(const Misc::Vec3f& direction)
    {
        Misc::Vec3f position = -direction;

        // This is based on the exterior sun orbit and won't make sense for interiors, see WeatherManager::update
        position.z() = 400.f - std::abs(position.x());

        // The sun is not always synchronized with the sunlight because reasons
        const Misc::Vec3f sunlightPos = Settings::shaders().mMatchSunlightToSun ? position : -direction;
        mSunDirection = Misc::Vec4f(sunlightPos, 0.f);

        mSky->setSunDirection(position);
    }

    void RenderingManager::addCell(const MWWorld::CellStore* store)
    {
        mPathgrid->addCell(store);
        if (auto* scene = mObjects->worldScene())
            scene->addCell(store);

        if (store->getCell()->isExterior())
        {
            enableTerrain(true, store->getCell()->getWorldSpace());
            mTerrain->loadCell(store->getCell()->getGridX(), store->getCell()->getGridY());
        }
    }
    void RenderingManager::removeCell(const MWWorld::CellStore* store)
    {
        mPathgrid->removeCell(store);
        mActorsPaths->removeCell(store);
        mObjects->removeCell(store);

        if (store->getCell()->isExterior())
        {
            getWorldspaceChunkMgr(store->getCell()->getWorldSpace())
                .mTerrain->unloadCell(store->getCell()->getGridX(), store->getCell()->getGridY());
        }

        mWater->removeCell(store);
    }

    void RenderingManager::enableTerrain(bool enable, ESM::RefId worldspace)
    {
        if (enable)
        {
            WorldspaceChunkMgr& newChunks = getWorldspaceChunkMgr(worldspace);
            if (newChunks.mTerrain.get() != mTerrain)
            {
                mTerrain->enable(false);
                mTerrain = newChunks.mTerrain.get();
                mObjectPaging = newChunks.mObjectPaging.get();
            }
        }
        mQueryPages.reset();
        mTerrain->enable(enable);
    }

    void RenderingManager::setSkyEnabled(bool enabled)
    {
        mSky->setEnabled(enabled);
    }

    bool RenderingManager::toggleBorders()
    {
        bool borders = !mTerrain->getBordersVisible();
        mTerrain->setBordersVisible(borders);
        return borders;
    }

    bool RenderingManager::toggleRenderMode(RenderMode mode)
    {
        if (mode == Render_CollisionDebug || mode == Render_Pathgrid)
            return mPathgrid->toggleRenderMode(mode);
        else if (mode == Render_Wireframe)
        {
            mWireframe = !mWireframe;
            return mWireframe;
        }
        else if (mode == Render_Water)
        {
            return mWater->toggle();
        }
        else if (mode == Render_Scene)
        {
            const auto wm = MWBase::Environment::get().getWindowManager();
            unsigned int mask = wm->getCullMask();
            bool enabled = !(mask & sToggleWorldMask);
            if (enabled)
                mask |= sToggleWorldMask;
            else
                mask &= ~sToggleWorldMask;
            wm->setCullMask(mask);
            return enabled;
        }
        else if (mode == Render_NavMesh)
        {
            return mNavMesh->toggle();
        }
        else if (mode == Render_ActorsPaths)
        {
            return mActorsPaths->toggle();
        }
        else if (mode == Render_RecastMesh)
        {
            return mRecastMesh->toggle();
        }
        return false;
    }

    void RenderingManager::configureFog(const MWWorld::Cell& cell)
    {
        mFog->configure(mViewDistance, cell);
    }

    void RenderingManager::configureFog(
        float fogDepth, float underwaterFog, float dlFactor, float dlOffset, const Misc::Vec4f& color)
    {
        mFog->configure(mViewDistance, fogDepth, underwaterFog, dlFactor, dlOffset, color);
    }

    SkyManager* RenderingManager::getSkyManager()
    {
        return mSky.get();
    }

    void RenderingManager::update(float dt, bool paused)
    {
        reportStats();

        mWater->update(dt, paused);
        if (!paused)
            mEffectManager->update(dt);

        updateNavMesh();
        updateRecastMesh();

        if (mUpdateProjectionMatrix)
        {
            mUpdateProjectionMatrix = false;
            updateProjectionMatrix();
        }
        mCamera->update(dt, paused);

        const auto& frameTime = mViewer->time();
        mObjects->updatePoses(frameTime.mSimulation, frameTime.mFrame);
        if (mPlayerAnimation)
            mPlayerAnimation->updatePose(frameTime.mSimulation, frameTime.mFrame);

        const auto perspective = getPerspective();
        mCamera->updateCamera(perspective);
        if (!paused)
            mSky->update(dt, mCamera->getPosition());
        float fogStart = mFog->getFogStart(false);
        float fogEnd = mFog->getFogEnd(false);
        Misc::Vec4f fogColor = mFog->getFogColor(false);

        float fogUnderwaterStart = mFog->getFogStart(true);
        float fogUnderwaterEnd = mFog->getFogEnd(true);
        Misc::Vec4f fogUnderwaterColor = mFog->getFogColor(true);

        bool isUnderwater = mWater->isUnderwater(mCamera->getPosition());

        mPostProcessor->update(mViewer->width(), mViewer->height());
        if (auto* scene = mObjects->worldScene(); scene && scene->active())
        {
            const auto color = [](const Misc::Vec4f& c) { return Render::Color{ c.r(), c.g(), c.b(), c.a() }; };
            ExteriorFrame exterior;
            if (mViewer->getCullMask() & Mask_Debug)
                exterior.mDebugOverlay = mDebugOverlay;
            exterior.mTerrain = dynamic_cast<Terrain::QuadTreeWorld*>(mTerrain);
            // Select pages around the same body in either perspective. Detached
            // cameras still stream from the eye, and all culling uses the real eye.
            if (mPlayerNode && mCamera->getMode() != Camera::Mode::Static)
            {
                const auto& position = mPlayerNode->getPosition();
                exterior.mPageAnchor = { position.x(), position.y(), position.z() };
            }
            exterior.mTime = mViewer->time().mSimulation;
            mWater->describeSurface(exterior);
            exterior.mUnderwater = isUnderwater;
            exterior.mSunSpecular = mSunSpecular;
            mSky->describeSky(exterior, mViewer->getCullMask());
            scene->update(mCamera->getRenderView(), perspective, mSceneAmbient, color(mSunDiffuse), mSunDirection,
                color(isUnderwater ? fogUnderwaterColor : fogColor), isUnderwater ? fogUnderwaterStart : fogStart,
                isUnderwater ? fogUnderwaterEnd : fogEnd, mPlayerNode, std::move(exterior), mViewer->getCullMask());
        }
        {
            if (auto* presenter = dynamic_cast<InteriorPresenter*>(mViewer->presenter()))
            {
                std::vector<SceneUtil::PlacementPtr> effects;
                mEffectManager->appendRoots(effects);
                if (effects.empty())
                    mEffectSource.reset();
                else
                {
                    if (!mEffectSource)
                        mEffectSource = std::make_shared<SceneUtil::PlacementSource>();
                    mEffectSource->setRoots(effects, mViewer->getCullMask());
                }
                presenter->setEffects(mEffectSource);
            }
        }
    }

    void RenderingManager::updatePlayerPtr(const MWWorld::Ptr& ptr)
    {
        if (mPlayerAnimation.get())
        {
            setupPlayer(ptr);
            mPlayerAnimation->updatePtr(ptr);
        }
        mCamera->attachTo(ptr);
    }

    void RenderingManager::removePlayer(const MWWorld::Ptr& player)
    {
        mWater->removeEmitter(player);
    }

    void RenderingManager::rotateObject(const MWWorld::Ptr& ptr, const Misc::Rotation& rot)
    {
        if (ptr == mCamera->getTrackingPtr() && !mCamera->isVanityOrPreviewModeEnabled())
        {
            mCamera->rotateCameraToTrackingPtr();
        }

        ptr.getRefData().getBaseNode()->setAttitude(rot);
    }

    void RenderingManager::moveObject(const MWWorld::Ptr& ptr, const Misc::Vec3f& pos)
    {
        ptr.getRefData().getBaseNode()->setPosition(pos);
    }

    void RenderingManager::scaleObject(const MWWorld::Ptr& ptr, const Misc::Vec3f& scale)
    {
        ptr.getRefData().getBaseNode()->setScale(scale);

        if (ptr == mCamera->getTrackingPtr()) // update height of camera
            mCamera->processViewChange();
    }

    void RenderingManager::removeObject(const MWWorld::Ptr& ptr)
    {
        mActorsPaths->remove(ptr);
        mObjects->removeObject(ptr);
        mWater->removeEmitter(ptr);
    }

    void RenderingManager::setWaterEnabled(bool enabled)
    {
        mWater->setEnabled(enabled);

    }

    void RenderingManager::setWaterHeight(float height)
    {
        mWater->setHeight(height);

    }

    std::vector<char> RenderingManager::screenshot(int w, int h)
    {
        try
        {
            return mScreenshotManager->screenshot(w, h);
        }
        catch (const std::exception& error)
        {
            Log(Debug::Error) << "Unable to capture save preview: " << error.what();
            return {};
        }
    }

    Misc::Boundsf RenderingManager::getObjectBounds(const MWWorld::Ptr& ptr, unsigned int ignoreMask) const
    {
        SceneUtil::Placement* baseNode = ptr.getRefData().getBaseNode();
        if (baseNode == nullptr)
            return {};
        return baseNode->bounds(~ignoreMask);
    }

    RenderingManager::RayResult RenderingManager::castRay(const Misc::Vec3f& origin, const Misc::Vec3f& dest,
        bool ignorePlayer, bool ignoreActors, bool ignoreTerrain, std::span<const MWWorld::Ptr> ignoreList,
        const RayFilter& filter)
    {
        unsigned mask = ~(Mask_RenderToTexture | Mask_Sky | Mask_Debug | Mask_Effect | Mask_Water | Mask_SimpleWater
            | Mask_Groundcover);
        if (ignorePlayer)
            mask &= ~Mask_Player;
        if (ignoreActors)
            mask &= ~(Mask_Actor | Mask_Player);
        if (ignoreTerrain)
            mask &= ~Mask_Terrain;

        const auto& frameTime = mViewer->time();
        using namespace Misc::Convert;
        const auto from = toGlmDouble(Misc::Vec3d(origin));
        const auto to = toGlmDouble(Misc::Vec3d(dest));
        std::vector<RayResult> candidates;
        const auto add = [&](RayResult result, const auto& hit) {
            result.mHit = true;
            result.mHitPointWorld = fromGlm(glm::vec3(hit.mPosition));
            result.mHitNormalWorld = fromGlm(glm::vec3(hit.mNormal));
            result.mRatio = static_cast<float>(hit.mFraction);
            candidates.push_back(std::move(result));
        };
        auto test = [&](const MWWorld::Ptr& ptr) {
            if (const auto* placement = ptr.getRefData().getBaseNode())
                if (auto hit = placement->pick(from, to, mask))
                {
                    RayResult result{};
                    result.mHitObject = ptr;
                    add(std::move(result), *hit);
                }
        };
        mObjects->visit(test);
        if (mPlayerAnimation)
            test(mPlayerAnimation->getPtr());

        if (auto* world = dynamic_cast<Terrain::QuadTreeWorld*>(mTerrain);
            world && world->enabled() && (!ignoreTerrain || mObjectPaging))
        {
            if (!mQueryPages)
                mQueryPages = std::make_unique<Terrain::PageView>();
            world->selectPages(*mQueryPages, origin, frameTime.mReference);
            for (const auto& page : mQueryPages->mPages)
            {
                if (!ignoreTerrain)
                    if (auto hit = page->mLand->mRoot->pick(from, to, mask))
                        add(RayResult{}, *hit);
                for (const auto& objects : page->mObjects)
                    for (const auto& [ref, placement] : objects->mPickable)
                        if (auto hit = placement->pick(from, to, mask))
                        {
                            RayResult result{};
                            result.mHitRefnum = ref;
                            add(std::move(result), *hit);
                        }
            }
        }
        std::stable_sort(
            candidates.begin(), candidates.end(), [](const auto& a, const auto& b) { return a.mRatio < b.mRatio; });
        for (const auto& result : candidates)
        {
            if (std::any_of(ignoreList.begin(), ignoreList.end(), [&](const MWWorld::Ptr& ignored) {
                    return ignored == result.mHitObject
                        || (result.mHitRefnum.isSet() && !ignored.isEmpty()
                            && ignored.getCellRef().getRefNum() == result.mHitRefnum);
                }))
                continue;
            if (filter)
            {
                auto object = result.mHitObject;
                if (object.isEmpty() && result.mHitRefnum.isSet())
                    object = MWBase::Environment::get().getWorldModel()->getPtr(result.mHitRefnum);
                if (!filter(object))
                    continue;
            }
            return result;
        }
        return {};
    }

    RenderingManager::RayResult RenderingManager::castCameraToViewportRay(
        const float nX, const float nY, float maxDistance, bool ignorePlayer, bool ignoreActors, bool ignoreTerrain)
    {
        if (!(maxDistance > 0.f))
            return {};
        const auto& projection = mCamera->getProjectionMatrix();
        const auto inverse = glm::inverse(projection * mCamera->getViewMatrix());
        const auto unproject = [&](double z) {
            const auto p = inverse * glm::dvec4(nX * 2. - 1., 1. - nY * 2., z, 1.);
            return Misc::Convert::fromGlm(glm::vec3(p / p.w));
        };
        const auto clip = projection * glm::dvec4(0., 0., -maxDistance, 1.);
        return castRay(unproject(-1.), unproject(clip.z / clip.w), ignorePlayer, ignoreActors, ignoreTerrain);
    }

    void RenderingManager::updatePtr(const MWWorld::Ptr& old, const MWWorld::Ptr& updated)
    {
        mObjects->updatePtr(old, updated);
        mActorsPaths->updatePtr(old, updated);
    }

    std::shared_ptr<EffectModel> RenderingManager::createEffectModel(
        VFS::Path::NormalizedView path, std::string_view texture, bool spin)
    {
        auto model = std::make_shared<EffectModel>(*mResourceSystem, path, texture, spin, true, false);
        mEffectManager->track(model);
        return model;
    }

    void RenderingManager::spawnEffect(VFS::Path::NormalizedView model, std::string_view texture,
        const Misc::Vec3f& worldPosition, float scale, bool isMagicVFX, bool useAmbientLight, std::string_view effectId,
        bool loop)
    {
        mEffectManager->addEffect(model, texture, worldPosition, scale, isMagicVFX, useAmbientLight, effectId, loop);
    }

    void RenderingManager::removeEffect(std::string_view effectId)
    {
        mEffectManager->removeEffect(effectId);
    }

    void RenderingManager::notifyWorldSpaceChanged()
    {
        mEffectManager->clear();
        mWater->clearRipples();
    }

    void RenderingManager::clear()
    {
        mSky->setMoonColour(false);

        notifyWorldSpaceChanged();
        for (auto& [id, chunks] : mWorldspaceChunks)
            chunks.mObjectPaging->clear();
    }

    MWRender::Animation* RenderingManager::getAnimation(const MWWorld::Ptr& ptr)
    {
        if (mPlayerAnimation.get() && ptr == mPlayerAnimation->getPtr())
            return mPlayerAnimation.get();

        return mObjects->getAnimation(ptr);
    }

    const MWRender::Animation* RenderingManager::getAnimation(const MWWorld::ConstPtr& ptr) const
    {
        if (mPlayerAnimation.get() && ptr == mPlayerAnimation->getPtr())
            return mPlayerAnimation.get();

        return mObjects->getAnimation(ptr);
    }

    PostProcessor* RenderingManager::getPostProcessor()
    {
        return mPostProcessor.get();
    }

    void RenderingManager::setupPlayer(const MWWorld::Ptr& player)
    {
        if (!mPlayerNode)
        {
            mPlayerNode = std::make_shared<SceneUtil::Placement>();
            mPlayerNode->setNodeMask(Mask_Player);
        }
        player.getRefData().setBaseNode(mPlayerNode);

        mWater->removeEmitter(player);
        mWater->addEmitter(player);
    }

    void RenderingManager::renderPlayer(const MWWorld::Ptr& player)
    {
        mPlayerAnimation = std::make_unique<NpcAnimation>(player, mPlayerNode, mResourceSystem);

        mCamera->setAnimation(mPlayerAnimation.get());
        mCamera->attachTo(player);
    }

    void RenderingManager::rebuildPtr(const MWWorld::Ptr& ptr)
    {
        NpcAnimation* anim = nullptr;
        if (ptr == mPlayerAnimation->getPtr())
            anim = mPlayerAnimation.get();
        else
            anim = dynamic_cast<NpcAnimation*>(mObjects->getAnimation(ptr));
        if (anim)
        {
            anim->rebuild();
            if (mCamera->getTrackingPtr() == ptr)
            {
                mCamera->attachTo(ptr);
                mCamera->setAnimation(anim);
            }
        }
    }

    void RenderingManager::addWaterRippleEmitter(const MWWorld::Ptr& ptr)
    {
        mWater->addEmitter(ptr);
    }

    void RenderingManager::removeWaterRippleEmitter(const MWWorld::Ptr& ptr)
    {
        mWater->removeEmitter(ptr);
    }

    void RenderingManager::emitWaterRipple(const Misc::Vec3f& pos)
    {
        mWater->emitRipple(pos);
    }

    Render::Perspective RenderingManager::getPerspective() const
    {
        if (mNearClip < 0.0f)
            throw std::runtime_error("Near clip is less than zero");
        if (mViewDistance < mNearClip)
            throw std::runtime_error("Viewing distance is less than near clip");

        const int width = mViewer->width();
        const int height = mViewer->height();

        const float fov = mFieldOfViewOverridden ? mFieldOfViewOverride : mFieldOfView;
        return { fov, mNearClip, mViewDistance, width, height, { mProjectionOffset.x(), mProjectionOffset.y() } };
    }

    void RenderingManager::updateProjectionMatrix()
    {
        const auto perspective = getPerspective();
        mCamera->updateProjection(perspective);

        const float distance = terrainViewDistance();
        for (auto& [id, chunks] : mWorldspaceChunks)
            chunks.mTerrain->setViewDistance(distance);

    }

    void RenderingManager::updateTextureFiltering()
    {

        mTerrain->updateTextureFiltering();

    }

    void RenderingManager::updateAmbient()
    {
        Misc::Vec4f color = mAmbientColor;

        if (mNightEyeFactor > 0.f)
            color += Misc::Vec4f(0.7f, 0.7f, 0.7f, 0.0f) * mNightEyeFactor;

        mSceneAmbient = { color.r(), color.g(), color.b(), color.a() };
    }

    float RenderingManager::terrainViewDistance() const
    {
        if (!mDistantTerrain)
            return 0.f;

        // Fog is not radial. Keep terrain visible at the edges of the field of view.
        const float fov = mFieldOfViewOverridden ? mFieldOfViewOverride : mFieldOfView;
        return mViewDistance / std::cos(glm::radians(std::min(fov, 140.f)) / 2.f);
    }

    void RenderingManager::configureTerrain(WorldspaceChunkMgr& chunks)
    {
        chunks.mObjectPaging->configure(mDistantTerrain && mPageObjects, mPageActiveGrid, mPagingMinSize);
        chunks.mTerrain->setViewDistance(terrainViewDistance());
    }

    bool RenderingManager::terrainSettingsChanged() const
    {
        const auto& settings = Settings::terrain();
        if (mDistantTerrain != settings.mDistantTerrain)
            return true;
        // Ignore edits to inactive options and toggles reverted before confirmation.
        return mDistantTerrain && (mPageObjects != settings.mObjectPaging
            || (mPageObjects && (mPageActiveGrid != settings.mObjectPagingActiveGrid
                || mPagingMinSize != settings.mObjectPagingMinSize)));
    }

    void RenderingManager::reconfigureTerrain()
    {
        const auto& settings = Settings::terrain();
        mDistantTerrain = settings.mDistantTerrain;
        mPageObjects = settings.mObjectPaging;
        mPageActiveGrid = settings.mObjectPagingActiveGrid;
        mPagingMinSize = settings.mObjectPagingMinSize;
        for (auto& [id, chunks] : mWorldspaceChunks)
        {
            configureTerrain(chunks);
            // Paging changes can invalidate a view even when its distance was unchanged.
            chunks.mTerrain->rebuildViews();
        }
    }

    RenderingManager::WorldspaceChunkMgr& RenderingManager::getWorldspaceChunkMgr(ESM::RefId worldspace)
    {
        auto existingChunkMgr = mWorldspaceChunks.find(worldspace);
        if (existingChunkMgr != mWorldspaceChunks.end())
            return existingChunkMgr->second;
        RenderingManager::WorldspaceChunkMgr newChunkMgr;

        const float lodFactor = Settings::terrain().mLodFactor;
        const bool groundcover = Settings::groundcover().mEnabled && worldspace == ESM::Cell::sDefaultWorldspaceId;
        const double expiryDelay = Settings::cells().mCacheExpiryDelay;
        const int vertexLodMod = Settings::terrain().mVertexLodMod;
        const bool debugChunks = Settings::terrain().mDebugChunks;
        auto quadTreeWorld = std::make_unique<Terrain::QuadTreeWorld>(
            mResourceSystem, mTerrainStorage.get(), lodFactor, vertexLodMod, debugChunks, worldspace, expiryDelay);
        // Keep the tracker alive even with paging off so moved and disabled objects stay excluded.
        newChunkMgr.mObjectPaging = std::make_unique<ObjectPaging>(mResourceSystem->getSceneManager(), worldspace);
        quadTreeWorld->addChunkManager(newChunkMgr.mObjectPaging.get());
        mResourceSystem->addResourceManager(newChunkMgr.mObjectPaging.get());
        if (groundcover)
        {
            const float groundcoverDistance = Settings::groundcover().mRenderingDistance;
            const float density = Settings::groundcover().mDensity;

            newChunkMgr.mGroundcover = std::make_unique<Groundcover>(
                mResourceSystem->getSceneManager(), density, groundcoverDistance, mGroundCoverStore);
            quadTreeWorld->addChunkManager(newChunkMgr.mGroundcover.get());
            mResourceSystem->addResourceManager(newChunkMgr.mGroundcover.get());
        }
        newChunkMgr.mTerrain = std::move(quadTreeWorld);
        configureTerrain(newChunkMgr);

        return mWorldspaceChunks.emplace(worldspace, std::move(newChunkMgr)).first->second;
    }

    void RenderingManager::reportStats() const
    {
        Misc::FrameStats* stats = mViewer->getViewerStats().get();
        unsigned int frameNumber = mViewer->time().mFrame;
        if (stats->collectStats("resource"))
        {
            mTerrain->reportStats(frameNumber, stats);
        }
    }

    void RenderingManager::processChangedSettings(const Settings::CategorySettingVector& changed)
    {
        // Only perform a projection matrix update once if a relevant setting is changed.
        bool updateProjection = false;

        for (Settings::CategorySettingVector::const_iterator it = changed.begin(); it != changed.end(); ++it)
        {
            if (it->first == "Camera" && it->second == "field of view")
            {
                mFieldOfView = Settings::camera().mFieldOfView;
                updateProjection = true;
            }
            else if (it->first == "Video" && (it->second == "resolution x" || it->second == "resolution y"))
            {
                updateProjection = true;
            }
            else if (it->first == "Camera" && it->second == "viewing distance")
            {
                setViewDistance(Settings::camera().mViewingDistance);
            }
            else if (it->first == "General"
                && (it->second == "texture filter" || it->second == "texture mipmap" || it->second == "anisotropy"))
            {
                updateTextureFiltering();
            }
            else if (it->first == "Shaders"
                && (it->second == "minimum interior brightness" || it->second == "classic falloff"
                    || it->second == "clustered lighting"))
            {
                if (MWMechanics::getPlayer().isInCell())
                    configureAmbient(*MWMechanics::getPlayer().getCell()->getCell());
            }
            else if (it->first == "Post Processing" && it->second == "enabled")
            {
                if (Settings::postProcessing().mEnabled)
                    mPostProcessor->enable();
                else
                {
                    mPostProcessor->disable();
                    if (auto* hud = MWBase::Environment::get().getWindowManager()->getPostProcessorHud())
                        hud->setVisible(false);
                }
            }
        }

        if (updateProjection)
        {
            updateProjectionMatrix();
        }
    }

    void RenderingManager::setViewDistance(float distance, bool delay)
    {
        mViewDistance = distance;

        if (delay)
        {
            mUpdateProjectionMatrix = true;
            return;
        }

        updateProjectionMatrix();
    }

    float RenderingManager::getTerrainHeightAt(const Misc::Vec3f& pos, ESM::RefId worldspace)
    {
        return getWorldspaceChunkMgr(worldspace).mTerrain->getHeightAt(pos);
    }

    void RenderingManager::overrideFieldOfView(float val)
    {
        if (mFieldOfViewOverridden != true || mFieldOfViewOverride != val)
        {
            mFieldOfViewOverridden = true;
            mFieldOfViewOverride = val;
            updateProjectionMatrix();
        }
    }

    void RenderingManager::setFieldOfView(float val)
    {
        mFieldOfView = val;
        mUpdateProjectionMatrix = true;
    }

    float RenderingManager::getFieldOfView() const
    {
        return mFieldOfViewOverridden ? mFieldOfViewOverridden : mFieldOfView;
    }

    namespace
    {
        std::shared_ptr<const Render::StaticModel> modelForBounds(
            Resource::ResourceSystem& resources, VFS::Path::NormalizedView path)
        {
            try
            {
                if (path.extension() == VFS::Path::ExtensionView("nif"))
                    if (auto cached = resources.getNifFileManager()->getStaticModel(path))
                        return cached;
            }
            catch (const std::exception&)
            {
                // Fall through to the native marker for missing or malformed files.
            }
            return resources.getSceneManager()->getSceneModel(path);
        }
    }

    Misc::Vec3f RenderingManager::getHalfExtents(const MWWorld::ConstPtr& object) const
    {
        Misc::Vec3f halfExtents(0, 0, 0);
        VFS::Path::Normalized modelName(object.getClass().getCorrectedModel(object));
        if (modelName.empty())
            return halfExtents;

        const auto model = modelForBounds(*mResourceSystem, modelName);
        return Misc::Convert::fromGlm(glm::vec3((model->mMax - model->mMin) * .5));
    }

    Misc::Boundsf RenderingManager::getCullSafeBoundingBox(const MWWorld::Ptr& ptr) const
    {
        if (ptr.isEmpty())
            return {};

        std::shared_ptr<SceneUtil::Placement> rootNode = ptr.getRefData().placement();

        // Recalculate bounds on the ptr's template when the object is not loaded or is loaded but paged
        MWWorld::Scene* worldScene = MWBase::Environment::get().getWorldScene();
        if (!rootNode || worldScene->isPagedRef(ptr))
        {
            const VFS::Path::Normalized model(ptr.getClass().getCorrectedModel(ptr));

            if (model.empty())
                return {};

            if (!ptr.getClass().isActor())
            {
                if (auto data = modelForBounds(*mResourceSystem, model))
                {
                    const auto& position = ptr.getCellRef().getPosition();
                    const auto& angles = position.rot;
                    const auto rotation = glm::angleAxis(-double(angles[2]), glm::dvec3(0, 0, 1))
                        * glm::angleAxis(-double(angles[1]), glm::dvec3(0, 1, 0))
                        * glm::angleAxis(-double(angles[0]), glm::dvec3(1, 0, 0));
                    const auto center = glm::dvec3(Misc::Convert::toGlm(position.asVec3()));
                    Misc::Boundsf result;
                    for (unsigned i = 0; i < 8; ++i)
                    {
                        glm::dvec3 p;
                        for (unsigned axis = 0; axis < 3; ++axis)
                            p[axis] = (i & (1u << axis) ? data->mMax : data->mMin)[axis];
                        result.expandBy(Misc::Convert::fromGlm(
                            glm::vec3(center + rotation * (p * double(ptr.getCellRef().getScale())))));
                    }
                    return result;
                }
            }

            rootNode = std::make_shared<SceneUtil::Placement>();
            rootNode->setStaticModel(modelForBounds(*mResourceSystem, model));

            const float refScale = ptr.getCellRef().getScale();
            rootNode->setScale({ refScale, refScale, refScale });
            const auto& rotation = ptr.getCellRef().getPosition().rot;
            if (!ptr.getClass().isActor())
                rootNode->setAttitude(Misc::Rotation(rotation[0], Misc::Vec3f(-1, 0, 0))
                    * Misc::Rotation(rotation[1], Misc::Vec3f(0, -1, 0))
                    * Misc::Rotation(rotation[2], Misc::Vec3f(0, 0, -1)));
            rootNode->setPosition(ptr.getCellRef().getPosition().asVec3());

            std::unique_ptr<Animation> animation;

            if (ptr.getClass().isNpc())
            {
                rootNode->setNodeMask(Mask_Actor);
                animation = std::make_unique<NpcAnimation>(ptr, rootNode, mResourceSystem);
                animation->updatePose(0., 0);
            }
        }

        return rootNode->bounds(~(Mask_ParticleSystem | Mask_Effect));
    }

    void RenderingManager::resetFieldOfView()
    {
        if (mFieldOfViewOverridden == true)
        {
            mFieldOfViewOverridden = false;

            updateProjectionMatrix();
        }
    }
    void RenderingManager::exportSceneGraph(const MWWorld::Ptr& ptr, const std::filesystem::path& filename)
    {
        std::vector<SceneUtil::PlacementPtr> roots;
        const auto add = [&](const MWWorld::Ptr& object) {
            if (auto placement = object.getRefData().placement())
                roots.push_back(std::move(placement));
        };
        if (!ptr.isEmpty())
            add(ptr);
        else
        {
            mObjects->visit(add);
            if (mPlayerNode)
                roots.push_back(mPlayerNode);
            mEffectManager->appendRoots(roots);
        }
        auto* capture = dynamic_cast<SceneCapture*>(mViewer->presenter());
        if (roots.empty() || !capture)
            throw std::runtime_error("No scene available for export");
        SceneUtil::PlacementSource source;
        source.setRoots(roots);
        capture->writeHierarchy(source.snapshot(), filename);
    }

    LandManager* RenderingManager::getLandManager() const
    {
        return mTerrainStorage->getLandManager();
    }

    void RenderingManager::updateActorPath(const MWWorld::ConstPtr& actor, const std::deque<Misc::Vec3f>& path,
        const DetourNavigator::AgentBounds& agentBounds, const Misc::Vec3f& start, const Misc::Vec3f& end) const
    {
        mActorsPaths->update(actor, path, agentBounds, start, end, mNavigator.getSettings());
    }

    void RenderingManager::removeActorPath(const MWWorld::ConstPtr& actor) const
    {
        mActorsPaths->remove(actor);
    }

    void RenderingManager::setNavMeshNumber(const std::size_t value)
    {
        mNavMeshNumber = value;
    }

    void RenderingManager::updateNavMesh()
    {
        if (!mNavMesh->isEnabled())
            return;

        const auto navMeshes = mNavigator.getNavMeshes();

        auto it = navMeshes.begin();
        for (std::size_t i = 0; it != navMeshes.end() && i < mNavMeshNumber; ++i)
            ++it;
        if (it == navMeshes.end())
        {
            mNavMesh->reset();
        }
        else
        {
            try
            {
                mNavMesh->update(it->second, mNavMeshNumber, mNavigator.getSettings());
            }
            catch (const std::exception& e)
            {
                Log(Debug::Error) << "NavMesh render update exception: " << e.what();
            }
        }
    }

    void RenderingManager::updateRecastMesh()
    {
        if (!mRecastMesh->isEnabled())
            return;

        mRecastMesh->update(mNavigator.getRecastMeshTiles(), mNavigator.getSettings());
    }

    void RenderingManager::setActiveGrid(const Misc::Vec4i& grid)
    {
        mTerrain->setActiveGrid(grid);
    }
    bool RenderingManager::pagingEnableObject(int type, const MWWorld::ConstPtr& ptr, bool enabled)
    {
        if (!ptr.isInCell() || !ptr.getCell()->isExterior())
            return false;
        auto& chunks = getWorldspaceChunkMgr(ptr.getCell()->getCell()->getWorldSpace());
        if (!chunks.mObjectPaging)
            return false;
        if (chunks.mObjectPaging->enableObject(type, ptr.getCellRef().getRefNum(),
                ptr.getCellRef().getPosition().asVec3(),
                Misc::Vec2i(ptr.getCell()->getCell()->getGridX(), ptr.getCell()->getCell()->getGridY()), enabled))
        {
            chunks.mTerrain->rebuildViews();
            return true;
        }
        return false;
    }
    void RenderingManager::pagingBlacklistObject(int type, const MWWorld::ConstPtr& ptr)
    {
        if (!ptr.isInCell() || !ptr.getCell()->isExterior())
            return;
        auto& chunks = getWorldspaceChunkMgr(ptr.getCell()->getCell()->getWorldSpace());
        if (!chunks.mObjectPaging)
            return;
        ESM::RefNum refnum = ptr.getCellRef().getRefNum();
        if (!refnum.hasContentFile())
            return;
        if (chunks.mObjectPaging->blacklistObject(type, refnum, ptr.getCellRef().getPosition().asVec3(),
                Misc::Vec2i(ptr.getCell()->getCell()->getGridX(), ptr.getCell()->getCell()->getGridY())))
            chunks.mTerrain->rebuildViews();
    }
    bool RenderingManager::pagingUnlockCache()
    {
        bool changed = false;
        for (auto& [id, chunks] : mWorldspaceChunks)
            if (chunks.mObjectPaging && chunks.mObjectPaging->unlockCache())
            {
                chunks.mTerrain->rebuildViews();
                changed = true;
            }
        return changed;
    }
    void RenderingManager::getPagedRefnums(const Misc::Vec4i& activeGrid, std::vector<ESM::RefNum>& out)
    {
        if (mObjectPaging)
            mObjectPaging->getPagedRefnums(activeGrid, out);
    }

    void RenderingManager::setNavMeshMode(Settings::NavMeshRenderMode value)
    {
        mNavMesh->setMode(value);
    }
}
