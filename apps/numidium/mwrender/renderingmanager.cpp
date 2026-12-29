#include "renderingmanager.hpp"
#include "../mwworld/worldmodel.hpp"
#include "worldscene.hpp"
#include <components/render/hierarchy.hpp>
#include <components/sceneutil/frameextractor.hpp>
#include <components/sceneutil/frameloop.hpp>

#include <cstdlib>
#include <sstream>

#include <osg/ClipControl>
#include <osg/Group>
#include <osg/Image>
#include <osg/Matrix>
#include <osg/UserDataContainer>

#include <components/misc/convert.hpp>
#include <glm/matrix.hpp>

#include <components/myguiplatform/uipresenter.hpp>
#include <components/nifosg/nifloader.hpp>
#include <components/sptosg/sptloader.hpp>

#include <components/debug/debuglog.hpp>

#include <components/resource/imagemanager.hpp>
#include <components/resource/keyframemanager.hpp>
#include <components/resource/niffilemanager.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/resource/scenemodel.hpp>

#include <components/shader/removedalphafunc.hpp>
#include <components/shader/shadermanager.hpp>

#include <components/settings/values.hpp>

#include <components/sceneutil/depth.hpp>
#include <components/sceneutil/lightmanager.hpp>
#include <components/sceneutil/material.hpp>
#include <components/sceneutil/positionattitudetransform.hpp>
#include <components/sceneutil/renderdata.hpp>
#include <components/sceneutil/stateupdater.hpp>
#include <components/sceneutil/texmat.hpp>
#include <components/sceneutil/userdata.hpp>
#include <components/sceneutil/visitor.hpp>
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
#include "util.hpp"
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
                for (const VFS::Path::Normalized& v : mModels)
                    mResourceSystem->getSceneManager()->getTemplate(v);
                for (const auto& path : mActorModels)
                {
                    auto* manager = mResourceSystem->getSceneManager();
                    if (!manager->getSceneModel(path))
                        manager->getTemplate(path);
                }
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

        std::vector<VFS::Path::Normalized> mModels, mActorModels;
        std::vector<VFS::Path::Normalized> mTextures;
        std::vector<VFS::Path::Normalized> mKeyframes;

    private:
        Resource::ResourceSystem* mResourceSystem;
    };

    RenderingManager::RenderingManager(SceneUtil::FrameLoop* viewer, osg::ref_ptr<osg::Group> rootNode,
        Resource::ResourceSystem* resourceSystem, const std::shared_ptr<SceneUtil::WorkQueue>& workQueue,
        DetourNavigator::Navigator& navigator, const MWWorld::GroundcoverStore& groundcoverStore,
        SceneUtil::UnrefQueue& unrefQueue)
        : mSkyBlending(Settings::fog().mSkyBlending)
        , mViewer(viewer)
        , mRootNode(rootNode)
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
        bool reverseZ = SceneUtil::AutoDepth::isReversed();

        resourceSystem->getSceneManager()->setParticleSystemMask(MWRender::Mask_ParticleSystem);
        resourceSystem->getSceneManager()->setAutoUseNormalMaps(Settings::shaders().mAutoUseObjectNormalMaps);
        resourceSystem->getSceneManager()->setNormalMapPattern(Settings::shaders().mNormalMapPattern);
        resourceSystem->getSceneManager()->setNormalHeightMapPattern(Settings::shaders().mNormalHeightMapPattern);
        resourceSystem->getSceneManager()->setAutoUseSpecularMaps(Settings::shaders().mAutoUseObjectSpecularMaps);
        resourceSystem->getSceneManager()->setSpecularMapPattern(Settings::shaders().mSpecularMapPattern);
        resourceSystem->getSceneManager()->setConvertAlphaTestToAlphaToCoverage(shouldAddMSAAIntermediateTarget());
        resourceSystem->getSceneManager()->setAdjustCoverageForAlphaTest(
            Settings::shaders().mAdjustCoverageForAlphaTest);

        osg::ref_ptr<SceneUtil::LightManager> sceneRoot = new SceneUtil::LightManager(
            SceneUtil::LightSettings{
                .mClusteredLighting = Settings::shaders().mClusteredLighting,
                .mMaxLights = Settings::shaders().mMaxLights,
                .mMaximumLightDistance = Settings::shaders().mMaximumLightDistance,
                .mLightFadeStart = Settings::shaders().mLightFadeStart,
                .mLightRadiusMultiplier = Settings::shaders().mLightRadiusMultiplier,
            },
            resourceSystem);

        resourceSystem->getSceneManager()->setSupportsClusteredLighting(sceneRoot->isClusteredSupported());

        sceneRoot->setLightingMask(Mask_Lighting);
        mSceneRoot = sceneRoot;
        sceneRoot->setNodeMask(Mask_Scene);
        sceneRoot->setName("Scene Root");

        mRootNode->addChild(sceneRoot);

        Shader::ShaderManager::DefineMap globalDefines = Shader::getDefaultDefines();
        Shader::ShaderManager::DefineMap lightDefines = sceneRoot->getLightDefines();

        globalDefines["forcePPL"] = Settings::shaders().mForcePerPixelLighting ? "1" : "0";
        globalDefines["clamp"] = Settings::shaders().mClampLighting ? "1" : "0";
        globalDefines["preLightEnv"] = Settings::shaders().mApplyLightingToEnvironmentMaps ? "1" : "0";
        globalDefines["classicFalloff"] = Settings::shaders().mClassicFalloff ? "1" : "0";
        const bool exponentialFog = Settings::fog().mExponentialFog;
        globalDefines["radialFog"] = (exponentialFog || Settings::fog().mRadialFog) ? "1" : "0";
        globalDefines["exponentialFog"] = exponentialFog ? "1" : "0";
        globalDefines["skyBlending"] = mSkyBlending ? "1" : "0";
        globalDefines["particlePointLighting"] = Settings::shaders().mParticlePointLighting ? "1" : "0";

        for (auto itr = lightDefines.begin(); itr != lightDefines.end(); itr++)
            globalDefines[itr->first] = itr->second;

        // Refactor this at some point - most shaders don't care about these defines
        const float groundcoverDistance = Settings::groundcover().mRenderingDistance;
        globalDefines["groundcoverFadeStart"] = std::to_string(groundcoverDistance * 0.9f);
        globalDefines["groundcoverFadeEnd"] = std::to_string(groundcoverDistance);
        globalDefines["groundcoverStompMode"] = std::to_string(Settings::groundcover().mStompMode);
        globalDefines["groundcoverStompIntensity"] = std::to_string(Settings::groundcover().mStompIntensity);

        globalDefines["reverseZ"] = reverseZ ? "1" : "0";

        // It is unnecessary to stop/start the viewer as no frames are being rendered yet.
        mResourceSystem->getSceneManager()->getShaderManager().setGlobalDefines(globalDefines);

        mNavMesh = std::make_unique<NavMesh>(mRootNode, mWorkQueue, Settings::navigator().mEnableNavMeshRender,
            Settings::navigator().mNavMeshRenderMode);
        mActorsPaths = std::make_unique<ActorsPaths>(mRootNode, Settings::navigator().mEnableAgentsPathsRender);
        mRecastMesh = std::make_unique<RecastMesh>(mRootNode, Settings::navigator().mEnableRecastMeshRender);
        mPathgrid = std::make_unique<Pathgrid>(mRootNode);

        mObjects = std::make_unique<Objects>(mResourceSystem, sceneRoot, unrefQueue);
        auto* camera = mViewer->getCamera();
        if (auto* presenter = dynamic_cast<InteriorPresenter*>(mViewer->presenter()))
            mObjects->setWorldScene(std::make_unique<WorldScene>(*presenter, *camera, *mResourceSystem));

        mEffectManager = std::make_unique<EffectManager>(sceneRoot, mResourceSystem);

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

        mStateUpdater = new SceneUtil::StateUpdater();
        sceneRoot->addUpdateCallback(mStateUpdater);

        mSharedUniformStateUpdater = new SceneUtil::SharedUniformStateUpdater(Settings::fog().mSkyBlendingStart);
        rootNode->addUpdateCallback(mSharedUniformStateUpdater);

        mPerViewUniformStateUpdater = new SceneUtil::PerViewUniformStateUpdater(mResourceSystem->getSceneManager(),
            mResourceSystem->getSceneManager()->getShaderManager().reserveGlobalTextureUnits(
                Shader::ShaderManager::Slot::OpaqueDepthTexture),
            mResourceSystem->getSceneManager()->getShaderManager().reserveGlobalTextureUnits(
                Shader::ShaderManager::Slot::OpaqueColorTexture));
        rootNode->addCullCallback(mPerViewUniformStateUpdater);

        const auto* viewport = viewer->getCamera()->getViewport();
        mPostProcessor = std::make_unique<PostProcessor>(
            *resourceSystem, static_cast<int>(viewport->width()), static_cast<int>(viewport->height()));
        resourceSystem->getSceneManager()->setWeatherParticleOcclusion(Settings::shaders().mWeatherParticleOcclusion);

        // water goes after terrain for correct waterculling order
        mWater = std::make_unique<Water>(*resourceSystem);

        mCamera = std::make_unique<Camera>(mViewer->getCamera());

        mScreenshotManager = std::make_unique<ScreenshotManager>(viewer);


        mSunLight = std::make_shared<SceneUtil::Light>();
        mSunLight->setDiffuse(osg::Vec4f(0, 0, 0, 1));
        mSunLight->setAmbient(osg::Vec4f(0, 0, 0, 1));
        mSunLight->setSpecular(osg::Vec4f(0, 0, 0, 0));
        mSunLight->setConstantAttenuation(1.f);
        sceneRoot->setSunlight(mSunLight);

        sceneRoot->getOrCreateStateSet()->setMode(GL_CULL_FACE, osg::StateAttribute::ON);
        sceneRoot->getOrCreateStateSet()->setMode(GL_NORMALIZE, osg::StateAttribute::ON);
        osg::ref_ptr<SceneUtil::Material> defaultMat(new SceneUtil::Material);
        defaultMat->updateStateSet(sceneRoot->getOrCreateStateSet());
        sceneRoot->getOrCreateStateSet()->setAttribute(defaultMat);
        sceneRoot->getOrCreateStateSet()->addUniform(new osg::Uniform("distortionStrength", 0.f));
        sceneRoot->getOrCreateStateSet()->addUniform(new osg::Uniform("alpha", 1.f));
        sceneRoot->getOrCreateStateSet()->addUniform(new osg::Uniform("actorFade", 1.f));

        resourceSystem->getSceneManager()->setUpNormalsRTForStateSet(sceneRoot->getOrCreateStateSet(), true);

        mFog = std::make_unique<FogManager>();

        mSky = std::make_unique<SkyManager>(
            sceneRoot, mViewer->getCamera(), resourceSystem->getSceneManager());

        osg::Camera::CullingMode cullingMode = osg::Camera::DEFAULT_CULLING | osg::Camera::FAR_PLANE_CULLING;

        if (!Settings::camera().mSmallFeatureCulling)
            cullingMode &= ~(osg::Camera::SMALL_FEATURE_CULLING);
        else
        {
            mViewer->getCamera()->setSmallFeatureCullingPixelSize(Settings::camera().mSmallFeatureCullingPixelSize);
            cullingMode |= osg::Camera::SMALL_FEATURE_CULLING;
        }

        mViewer->getCamera()->setComputeNearFarMode(osg::Camera::DO_NOT_COMPUTE_NEAR_FAR);
        mViewer->getCamera()->setCullingMode(cullingMode);
        mViewer->getCamera()->setName(Constants::SceneCamera);

        auto mask = ~(Mask_UpdateVisitor | Mask_SimpleWater);
        MWBase::Environment::get().getWindowManager()->setCullMask(mask);
        NifOsg::Loader::setHiddenNodeMask(Mask_UpdateVisitor);
        NifOsg::Loader::setIntersectionDisabledNodeMask(Mask_Effect);
        NifOsg::Loader::setSoftEffectEnabled(Settings::shaders().mSoftParticles);
        SptOsg::Loader::setBillboardNodeMask(Mask_Billboard);

        mStateUpdater->setFogEnd(mViewDistance);

        // Hopefully, anything genuinely requiring the default alpha func of GL_ALWAYS explicitly sets it
        mViewer->getSceneData()->getOrCreateStateSet()->setAttribute(Shader::RemovedAlphaFunc::getInstance(GL_ALWAYS));
        // The transparent renderbin sets alpha testing on because that was faster on old GPUs. It's now slower and
        // breaks things.
        mRootNode->getOrCreateStateSet()->setMode(GL_ALPHA_TEST, osg::StateAttribute::OFF);

        if (reverseZ)
        {
            osg::ref_ptr<osg::ClipControl> clipcontrol
                = new osg::ClipControl(osg::ClipControl::LOWER_LEFT, osg::ClipControl::ZERO_TO_ONE);
            mRootNode->getOrCreateStateSet()->setAttributeAndModes(new SceneUtil::AutoDepth, osg::StateAttribute::ON);
            mRootNode->getOrCreateStateSet()->setAttributeAndModes(clipcontrol, osg::StateAttribute::ON);
        }

        SceneUtil::initTexMatForStateSet(*mViewer->getSceneData()->getOrCreateStateSet());

        mRootNode->getOrCreateStateSet()->setMode(
            GL_LIGHTING, osg::StateAttribute::OFF | osg::StateAttribute::PROTECTED | osg::StateAttribute::OVERRIDE);

        SceneUtil::setCameraClearDepth(mViewer->getCamera());

        updateProjectionMatrix();

        mViewer->getCamera()->setClearMask(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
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
        scene.updateIfDirty(mViewer->getFrameStamp());
    }

    std::unique_ptr<PreviewScene> RenderingManager::createPreviewScene(int width, int height, const MWWorld::Ptr& actor)
    {
        if (!actor.isEmpty())
            return std::make_unique<InventoryPreview>(mRootNode, mResourceSystem, actor, width, height);
        return std::make_unique<PreviewScene>(mRootNode, mResourceSystem, width, height);
    }

    std::unique_ptr<InventoryPreview> RenderingManager::createInventoryPreview(const MWWorld::Ptr& character)
    {
        return std::make_unique<InventoryPreview>(mRootNode, mResourceSystem, character);
    }

    std::unique_ptr<RaceSelectionPreview> RenderingManager::createRaceSelectionPreview()
    {
        return std::make_unique<RaceSelectionPreview>(mRootNode, mResourceSystem);
    }

    std::unique_ptr<LocalMap> RenderingManager::createLocalMap()
    {
        auto* presenter = mViewer->presenter();
        return std::make_unique<LocalMap>(mRootNode, dynamic_cast<MapCapture&>(*presenter));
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

        workItem->mActorModels.push_back(Settings::models().mXbaseanim);
        workItem->mActorModels.push_back(Settings::models().mXbaseanim1st);
        workItem->mActorModels.push_back(Settings::models().mXbaseanimfemale);
        workItem->mActorModels.push_back(Settings::models().mXargonianswimkna);

        workItem->mKeyframes.push_back(Settings::models().mXbaseanimkf);
        workItem->mKeyframes.push_back(Settings::models().mXbaseanim1stkf);
        workItem->mKeyframes.push_back(Settings::models().mXbaseanimfemalekf);
        workItem->mKeyframes.push_back(Settings::models().mXargonianswimknakf);

        workItem->mTextures.emplace_back("textures/_land_default.dds");

        mWorkQueue->addWorkItem(std::move(workItem));
    }

    double RenderingManager::getReferenceTime() const
    {
        return mViewer->getFrameStamp()->getReferenceTime();
    }

    SceneUtil::LightManager* RenderingManager::getLightRoot()
    {
        return mSceneRoot.get();
    }

    void RenderingManager::setNightEyeFactor(float factor)
    {
        if (factor != mNightEyeFactor)
        {
            mNightEyeFactor = factor;
            updateAmbient();
        }
    }

    void RenderingManager::setAmbientColour(const osg::Vec4f& colour)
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
        bool needsAdjusting = false;
        needsAdjusting = isInterior && (!Settings::shaders().mClassicFalloff || Settings::shaders().mClusteredLighting);

        osg::Vec4f ambient = SceneUtil::colourFromRGB(cell.getMood().mAmbiantColor);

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
                    ambient = osg::Vec4(
                        minimumAmbientLuminance, minimumAmbientLuminance, minimumAmbientLuminance, ambient.a());
                else
                    ambient *= minimumAmbientLuminance / relativeLuminance;
            }
        }

        setAmbientColour(ambient);

        osg::Vec4f diffuse = SceneUtil::colourFromRGB(cell.getMood().mDirectionalColor);

        setSunColour(diffuse, diffuse, 0.f);
        // This is total nonsense but it's what Morrowind uses
        static const osg::Vec4f interiorSunPos
            = osg::Vec4f(-1.f, osg::DegreesToRadians(45.f), osg::DegreesToRadians(45.f), 0.f);
        mSunLight->setPosition(interiorSunPos);
    }

    void RenderingManager::setSunColour(const osg::Vec4f& diffuse, const osg::Vec4f& specular, float sunVis)
    {
        // need to wrap this in a StateUpdater?
        mSunLight->setDiffuse(diffuse);
        mSunLight->setSpecular(osg::Vec4f(specular.x(), specular.y(), specular.z(), specular.w() * sunVis));
    }

    const osg::Vec4f& RenderingManager::getSunLightPosition() const
    {
        return mSunLight->getPosition();
    }

    void RenderingManager::setSunDirection(const osg::Vec3f& direction)
    {
        osg::Vec3f position = -direction;

        // This is based on the exterior sun orbit and won't make sense for interiors, see WeatherManager::update
        position.z() = 400.f - std::abs(position.x());

        // The sun is not always synchronized with the sunlight because reasons
        const osg::Vec3f sunlightPos = Settings::shaders().mMatchSunlightToSun ? position : -direction;
        // need to wrap this in a StateUpdater?
        mSunLight->setPosition(osg::Vec4f(sunlightPos, 0.f));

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
            bool wireframe = !mStateUpdater->getWireframe();
            mStateUpdater->setWireframe(wireframe);
            return wireframe;
        }
        else if (mode == Render_Water)
        {
            const bool enabled = mWater->toggle();
            mStateUpdater->setWaterEnabled(mWater->isVisible());
            return enabled;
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
        float fogDepth, float underwaterFog, float dlFactor, float dlOffset, const osg::Vec4f& color)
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
        {
            mEffectManager->update(dt);
            mSky->update(dt);

            float windSpeed = mSky->getBaseWindSpeed();
            mSharedUniformStateUpdater->setWindSpeed(windSpeed);
        }

        // A cell transition can reposition the player while simulation time is stopped.
        if (mPlayerAnimation)
            mSharedUniformStateUpdater->setPlayerPos(mPlayerAnimation->getPtr().getRefData().getPosition().asVec3());

        updateNavMesh();
        updateRecastMesh();

        if (mUpdateProjectionMatrix)
        {
            mUpdateProjectionMatrix = false;
            updateProjectionMatrix();
        }
        mCamera->update(dt, paused);

        const auto* stamp = mViewer->getFrameStamp();
        mObjects->updatePoses(stamp->getSimulationTime(), stamp->getFrameNumber());
        if (mPlayerAnimation)
            mPlayerAnimation->updatePose(stamp->getSimulationTime(), stamp->getFrameNumber());

        float fogStart = mFog->getFogStart(false);
        float fogEnd = mFog->getFogEnd(false);
        osg::Vec4f fogColor = mFog->getFogColor(false);

        float fogUnderwaterStart = mFog->getFogStart(true);
        float fogUnderwaterEnd = mFog->getFogEnd(true);
        osg::Vec4f fogUnderwaterColor = mFog->getFogColor(true);

        bool isUnderwater = mWater->isUnderwater(mCamera->getPosition());

        mStateUpdater->setFogColor(fogColor);
        mStateUpdater->setFogStart(fogStart);
        mStateUpdater->setFogEnd(fogEnd);
        mStateUpdater->setUnderwaterFogStart(fogUnderwaterStart);
        mStateUpdater->setUnderwaterFogEnd(fogUnderwaterEnd);
        mStateUpdater->setUnderwaterFogColor(fogUnderwaterColor);

        mViewer->getCamera()->setClearColor(isUnderwater ? fogUnderwaterColor : fogColor);

        const auto* viewport = mViewer->getCamera()->getViewport();
        mPostProcessor->update(static_cast<int>(viewport->width()), static_cast<int>(viewport->height()));
        if (auto* scene = mObjects->worldScene(); scene && scene->active())
        {
            const auto color = [](const osg::Vec4f& c) { return Render::Color{ c.r(), c.g(), c.b(), c.a() }; };
            ExteriorFrame exterior;
            exterior.mTerrain = dynamic_cast<Terrain::QuadTreeWorld*>(mTerrain);
            exterior.mTime = mViewer->getFrameStamp()->getSimulationTime();
            mWater->describeSurface(exterior);
            exterior.mUnderwater = isUnderwater;
            exterior.mSunSpecular = color(mSunLight->getSpecular());
            mSky->describeSky(exterior);
            scene->update(mCamera->getRenderView(), getPerspective(), color(mAmbientColor),
                color(mSunLight->getDiffuse()), mSunLight->getPosition(),
                color(isUnderwater ? fogUnderwaterColor : fogColor), isUnderwater ? fogUnderwaterStart : fogStart,
                isUnderwater ? fogUnderwaterEnd : fogEnd, mPlayerNode.get(), std::move(exterior));
        }
        auto* camera = mViewer->getCamera();
        {
            if (auto* presenter = dynamic_cast<InteriorPresenter*>(mViewer->presenter()))
            {
                // Both client scene models and projectiles are attached directly
                // to the lighting root. Free-standing effects own a transform too.
                std::vector<osg::Group*> effects;
                mEffectManager->appendRoots(effects);
                for (unsigned i = 0; i < mSceneRoot->getNumChildren(); ++i)
                {
                    auto* child = mSceneRoot->getChild(i);
                    if (child->getNodeMask() == Mask_Effect && child->asGroup())
                        effects.push_back(child->asGroup());
                }
                if (effects.empty())
                    mEffectSource.reset();
                else
                {
                    if (!mEffectSource)
                        mEffectSource = std::make_shared<SceneUtil::SceneBinding>();
                    mEffectSource->setRoots(effects, camera->getCullMask());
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

    void RenderingManager::rotateObject(const MWWorld::Ptr& ptr, const osg::Quat& rot)
    {
        if (ptr == mCamera->getTrackingPtr() && !mCamera->isVanityOrPreviewModeEnabled())
        {
            mCamera->rotateCameraToTrackingPtr();
        }

        ptr.getRefData().getBaseNode()->setAttitude(rot);
    }

    void RenderingManager::moveObject(const MWWorld::Ptr& ptr, const osg::Vec3f& pos)
    {
        ptr.getRefData().getBaseNode()->setPosition(pos);
    }

    void RenderingManager::scaleObject(const MWWorld::Ptr& ptr, const osg::Vec3f& scale)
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
        mSky->setWaterEnabled(enabled);
        mStateUpdater->setWaterEnabled(mWater->isVisible());

    }

    void RenderingManager::setWaterHeight(float height)
    {
        mWater->setHeight(height);
        mSky->setWaterHeight(height);
        mStateUpdater->setWaterHeight(height);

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

    osg::BoundingBox RenderingManager::getObjectBounds(const MWWorld::Ptr& ptr, unsigned int ignoreMask) const
    {
        SceneUtil::PositionAttitudeTransform* baseNode = ptr.getRefData().getBaseNode();
        if (baseNode == nullptr)
            return {};
        return SceneUtil::sceneBounds(*baseNode, ~ignoreMask);
    }

    RenderingManager::RayResult RenderingManager::castRay(const osg::Vec3f& origin, const osg::Vec3f& dest,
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

        const auto* stamp = mViewer->getFrameStamp();
        SceneUtil::QueryPages pages;
        if (auto* world = dynamic_cast<Terrain::QuadTreeWorld*>(mTerrain))
        {
            pages.mBranch = world->activePageRoot();
            if (pages.mBranch && (!ignoreTerrain || mObjectPaging))
            {
                if (!mQueryPages)
                    mQueryPages = std::make_unique<Terrain::PageView>();
                world->selectPages(*mQueryPages, origin, stamp->getReferenceTime());
                for (const auto& page : mQueryPages->mPages)
                    pages.mRoots.push_back(page.mRoot.get());
            }
        }

        using namespace Misc::Convert;
        const auto hits = SceneUtil::querySegment(*mRootNode, toGlmDouble(osg::Vec3d(origin)),
            toGlmDouble(osg::Vec3d(dest)), mask, stamp->getFrameNumber(), pages);
        for (const auto& hit : hits)
        {
            RayResult result{};
            bool terrain = false;
            unsigned offset = 0;
            for (auto* node : hit.mPath)
            {
                terrain |= (node->getNodeMask() & (Mask_Terrain | Mask_Water)) != 0;
                SceneUtil::forEachUserData<MWWorld::Ptr>(*node, [&](const MWWorld::Ptr& ptr) {
                    result.mHitObject = ptr;
                });
                SceneUtil::forEachUserData<RefnumMarker>(*node, [&](const RefnumMarker& marker) {
                    if (!result.mHitRefnum.isSet() && (!marker.mNumVertices
                            || (hit.mFirstVertex >= offset && hit.mFirstVertex - offset < marker.mNumVertices)))
                        result.mHitRefnum = marker.mRefnum;
                    offset += marker.mNumVertices;
                });
            }
            if (!terrain && result.mHitObject.isEmpty() && !result.mHitRefnum.isSet())
                continue;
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
            result.mHit = true;
            result.mHitPointWorld = toOsg(glm::vec3(hit.mPosition));
            result.mHitNormalWorld = toOsg(glm::vec3(hit.mNormal));
            result.mRatio = static_cast<float>(hit.mFraction);
            return result;
        }
        return {};
    }

    RenderingManager::RayResult RenderingManager::castCameraToViewportRay(
        const float nX, const float nY, float maxDistance, bool ignorePlayer, bool ignoreActors, bool ignoreTerrain)
    {
        if (!(maxDistance > 0.f))
            return {};
        const auto* camera = mViewer->getCamera();
        const auto projection = Misc::Convert::toGlmDouble(camera->getProjectionMatrix());
        const auto inverse = glm::inverse(projection * Misc::Convert::toGlmDouble(camera->getViewMatrix()));
        const auto unproject = [&](double z) {
            const auto p = inverse * glm::dvec4(nX * 2. - 1., 1. - nY * 2., z, 1.);
            return Misc::Convert::toOsg(glm::vec3(p / p.w));
        };
        const auto clip = projection * glm::dvec4(0., 0., -maxDistance, 1.);
        return castRay(unproject(-1.), unproject(clip.z / clip.w), ignorePlayer, ignoreActors, ignoreTerrain);
    }

    void RenderingManager::updatePtr(const MWWorld::Ptr& old, const MWWorld::Ptr& updated)
    {
        mObjects->updatePtr(old, updated);
        mActorsPaths->updatePtr(old, updated);
    }

    void RenderingManager::spawnEffect(VFS::Path::NormalizedView model, std::string_view texture,
        const osg::Vec3f& worldPosition, float scale, bool isMagicVFX, bool useAmbientLight, std::string_view effectId,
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
            mPlayerNode = new SceneUtil::PositionAttitudeTransform;
            mPlayerNode->setNodeMask(Mask_Player);
            mPlayerNode->setName("Player Root");
            mSceneRoot->addChild(mPlayerNode);
        }

        mPlayerNode->setUserDataContainer(new osg::DefaultUserDataContainer);
        SceneUtil::addUserData(*mPlayerNode, player);

        player.getRefData().setBaseNode(mPlayerNode);

        mWater->removeEmitter(player);
        mWater->addEmitter(player);
    }

    void RenderingManager::renderPlayer(const MWWorld::Ptr& player)
    {
        mPlayerAnimation = std::make_unique<NpcAnimation>(player, player.getRefData().getBaseNode(), mResourceSystem);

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

    void RenderingManager::emitWaterRipple(const osg::Vec3f& pos)
    {
        mWater->emitRipple(pos);
    }

    Render::Perspective RenderingManager::getPerspective() const
    {
        if (mNearClip < 0.0f)
            throw std::runtime_error("Near clip is less than zero");
        if (mViewDistance < mNearClip)
            throw std::runtime_error("Viewing distance is less than near clip");

        const int width = Settings::video().mResolutionX;
        const int height = Settings::video().mResolutionY;

        const float fov = mFieldOfViewOverridden ? mFieldOfViewOverride : mFieldOfView;
        return { fov, mNearClip, mViewDistance, width, height, { mProjectionOffset.x(), mProjectionOffset.y() } };
    }

    void RenderingManager::updateProjectionMatrix()
    {
        const auto perspective = getPerspective();
        const auto matrices = SceneUtil::projectionMatrices(perspective, SceneUtil::AutoDepth::isReversed());
        mViewer->getCamera()->setProjectionMatrix(matrices.mCulling);
        mPerViewUniformStateUpdater->setProjectionMatrix(matrices.mDrawing);

        mSharedUniformStateUpdater->setNear(perspective.mNear);
        mSharedUniformStateUpdater->setFar(perspective.mFar);

        setScreenRes(perspective.mWidth, perspective.mHeight);

        const float distance = terrainViewDistance();
        for (auto& [id, chunks] : mWorldspaceChunks)
            chunks.mTerrain->setViewDistance(distance);

    }

    void RenderingManager::setScreenRes(int width, int height)
    {
        mSharedUniformStateUpdater->setScreenRes(static_cast<float>(width), static_cast<float>(height));
    }

    void RenderingManager::updateTextureFiltering()
    {

        mResourceSystem->getSceneManager()->setFilterSettings(Settings::general().mTextureMagFilter,
            Settings::general().mTextureMinFilter, Settings::general().mTextureMipmap,
            static_cast<float>(Settings::general().mAnisotropy));

        mTerrain->updateTextureFiltering();

    }

    void RenderingManager::updateAmbient()
    {
        osg::Vec4f color = mAmbientColor;

        if (mNightEyeFactor > 0.f)
            color += osg::Vec4f(0.7f, 0.7f, 0.7f, 0.0f) * mNightEyeFactor;

        mSunLight->setAmbient(color);

        mStateUpdater->setAmbientColor(color);
    }

    float RenderingManager::terrainViewDistance() const
    {
        if (!mDistantTerrain)
            return 0.f;

        // Fog is not radial. Keep terrain visible at the edges of the field of view.
        const float fov = mFieldOfViewOverridden ? mFieldOfViewOverride : mFieldOfView;
        return mViewDistance / std::cos(osg::DegreesToRadians(std::min(fov, 140.f)) / 2.f);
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
        auto quadTreeWorld
            = std::make_unique<Terrain::QuadTreeWorld>(mSceneRoot, mResourceSystem, mTerrainStorage.get(), Mask_Terrain,
                Mask_Debug, lodFactor, vertexLodMod, debugChunks, worldspace, expiryDelay);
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
        newChunkMgr.mTerrain->enableHeightCullCallback(Settings::terrain().mWaterCulling);

        return mWorldspaceChunks.emplace(worldspace, std::move(newChunkMgr)).first->second;
    }

    void RenderingManager::reportStats() const
    {
        Misc::FrameStats* stats = mViewer->getViewerStats().get();
        unsigned int frameNumber = mViewer->getFrameStamp()->getFrameNumber();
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
            else if (it->first == "Shaders" && it->second == "minimum interior brightness")
            {
                if (MWMechanics::getPlayer().isInCell())
                    configureAmbient(*MWMechanics::getPlayer().getCell()->getCell());
            }
            else if (it->first == "Shaders"
                && (it->second == "force per pixel lighting" || it->second == "classic falloff"
                    || it->second == "clamp lighting"))
            {

                auto defines = mResourceSystem->getSceneManager()->getShaderManager().getGlobalDefines();
                defines["forcePPL"] = Settings::shaders().mForcePerPixelLighting ? "1" : "0";
                defines["classicFalloff"] = Settings::shaders().mClassicFalloff ? "1" : "0";
                defines["clamp"] = Settings::shaders().mClampLighting ? "1" : "0";
                mResourceSystem->getSceneManager()->getShaderManager().setGlobalDefines(defines);

                if (MWMechanics::getPlayer().isInCell() && it->second == "classic falloff")
                    configureAmbient(*MWMechanics::getPlayer().getCell()->getCell());

            }
            else if (it->first == "Shaders"
                && (it->second == "light radius multiplier" || it->second == "maximum light distance"
                    || it->second == "light fade start" || it->second == "max lights"
                    || it->second == "clustered lighting" || it->second == "particle point lighting"))
            {
                if (MWMechanics::getPlayer().isInCell())
                    configureAmbient(*MWMechanics::getPlayer().getCell()->getCell());


                if (it->second == "max lights" || it->second == "clustered lighting"
                    || it->second == "particle point lighting")
                {

                    mSceneRoot->updateMaxLights(Settings::shaders().mMaxLights);
                    mSceneRoot->enableClustered(Settings::shaders().mClusteredLighting);

                    auto defines = mResourceSystem->getSceneManager()->getShaderManager().getGlobalDefines();
                    for (const auto& [name, key] : getLightRoot()->getLightDefines())
                        defines[name] = key;
                    defines["particlePointLighting"] = Settings::shaders().mParticlePointLighting ? "1" : "0";
                    mResourceSystem->getSceneManager()->getShaderManager().setGlobalDefines(defines);

                    mStateUpdater->reset();

                }

                mSceneRoot->processChangedSettings(Settings::shaders().mLightRadiusMultiplier,
                    Settings::shaders().mMaximumLightDistance, Settings::shaders().mLightFadeStart);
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

    float RenderingManager::getTerrainHeightAt(const osg::Vec3f& pos, ESM::RefId worldspace)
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
                return resources.getSceneManager()->getSceneModel(path);
            }
            catch (const std::exception&)
            {
                // The legacy template loader supplies the configured missing-model marker.
                return {};
            }
        }
    }

    osg::Vec3f RenderingManager::getHalfExtents(const MWWorld::ConstPtr& object) const
    {
        osg::Vec3f halfExtents(0, 0, 0);
        VFS::Path::Normalized modelName(object.getClass().getCorrectedModel(object));
        if (modelName.empty())
            return halfExtents;

        if (auto model = modelForBounds(*mResourceSystem, modelName))
            return Misc::Convert::toOsg(glm::vec3((model->mMax - model->mMin) * 0.5));
        osg::ref_ptr<const osg::Node> node = mResourceSystem->getSceneManager()->getTemplate(modelName);
        const auto bounds = SceneUtil::sceneBounds(*node, ~(Mask_ParticleSystem | Mask_Effect));

        if (bounds.valid())
        {
            halfExtents[0] = std::abs(bounds.xMax() - bounds.xMin()) / 2.f;
            halfExtents[1] = std::abs(bounds.yMax() - bounds.yMin()) / 2.f;
            halfExtents[2] = std::abs(bounds.zMax() - bounds.zMin()) / 2.f;
        }

        return halfExtents;
    }

    osg::BoundingBox RenderingManager::getCullSafeBoundingBox(const MWWorld::Ptr& ptr) const
    {
        if (ptr.isEmpty())
            return {};

        osg::ref_ptr<SceneUtil::PositionAttitudeTransform> rootNode = ptr.getRefData().getBaseNode();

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
                    osg::BoundingBox result;
                    for (unsigned i = 0; i < 8; ++i)
                    {
                        glm::dvec3 p;
                        for (unsigned axis = 0; axis < 3; ++axis)
                            p[axis] = (i & (1u << axis) ? data->mMax : data->mMin)[axis];
                        result.expandBy(Misc::Convert::toOsg(
                            glm::vec3(center + rotation * (p * double(ptr.getCellRef().getScale())))));
                    }
                    return result;
                }
            }

            rootNode = new SceneUtil::PositionAttitudeTransform;
            // Hack even used by osg internally, osg's NodeVisitor won't accept const qualified nodes
            rootNode->addChild(const_cast<osg::Node*>(mResourceSystem->getSceneManager()->getTemplate(model).get()));

            const float refScale = ptr.getCellRef().getScale();
            rootNode->setScale({ refScale, refScale, refScale });
            const auto& rotation = ptr.getCellRef().getPosition().rot;
            if (!ptr.getClass().isActor())
                rootNode->setAttitude(osg::Quat(rotation[0], osg::Vec3(-1, 0, 0))
                    * osg::Quat(rotation[1], osg::Vec3(0, -1, 0)) * osg::Quat(rotation[2], osg::Vec3(0, 0, -1)));
            rootNode->setPosition(ptr.getCellRef().getPosition().asVec3());

            std::unique_ptr<Animation> animation;

            if (ptr.getClass().isNpc())
            {
                rootNode->setNodeMask(Mask_Actor);
                animation = std::make_unique<NpcAnimation>(ptr, osg::ref_ptr<osg::Group>(rootNode), mResourceSystem);
            }
        }

        return SceneUtil::sceneBounds(*rootNode, ~(Mask_ParticleSystem | Mask_Effect), true);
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
        osg::Node* node = mViewer->getSceneData();
        if (!ptr.isEmpty())
            node = ptr.getRefData().getBaseNode();

        auto* capture = dynamic_cast<SceneCapture*>(mViewer->presenter());
        if (!node || !capture)
            throw std::runtime_error("No scene available for export");
        capture->writeHierarchy(SceneUtil::describeHierarchy(*node), filename);
    }

    LandManager* RenderingManager::getLandManager() const
    {
        return mTerrainStorage->getLandManager();
    }

    void RenderingManager::updateActorPath(const MWWorld::ConstPtr& actor, const std::deque<osg::Vec3f>& path,
        const DetourNavigator::AgentBounds& agentBounds, const osg::Vec3f& start, const osg::Vec3f& end) const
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

    void RenderingManager::setActiveGrid(const osg::Vec4i& grid)
    {
        mTerrain->setActiveGrid(grid);
    }
    bool RenderingManager::pagingEnableObject(int type, const MWWorld::ConstPtr& ptr, bool enabled)
    {
        if (!ptr.isInCell() || !ptr.getCell()->isExterior() || !mObjectPaging)
            return false;
        if (mObjectPaging->enableObject(type, ptr.getCellRef().getRefNum(), ptr.getCellRef().getPosition().asVec3(),
                osg::Vec2i(ptr.getCell()->getCell()->getGridX(), ptr.getCell()->getCell()->getGridY()), enabled))
        {
            mTerrain->rebuildViews();
            return true;
        }
        return false;
    }
    void RenderingManager::pagingBlacklistObject(int type, const MWWorld::ConstPtr& ptr)
    {
        if (!ptr.isInCell() || !ptr.getCell()->isExterior() || !mObjectPaging)
            return;
        ESM::RefNum refnum = ptr.getCellRef().getRefNum();
        if (!refnum.hasContentFile())
            return;
        if (mObjectPaging->blacklistObject(type, refnum, ptr.getCellRef().getPosition().asVec3(),
                osg::Vec2i(ptr.getCell()->getCell()->getGridX(), ptr.getCell()->getCell()->getGridY())))
            mTerrain->rebuildViews();
    }
    bool RenderingManager::pagingUnlockCache()
    {
        if (mObjectPaging && mObjectPaging->unlockCache())
        {
            mTerrain->rebuildViews();
            return true;
        }
        return false;
    }
    void RenderingManager::getPagedRefnums(const osg::Vec4i& activeGrid, std::vector<ESM::RefNum>& out)
    {
        if (mObjectPaging)
            mObjectPaging->getPagedRefnums(activeGrid, out);
    }

    void RenderingManager::setNavMeshMode(Settings::NavMeshRenderMode value)
    {
        mNavMesh->setMode(value);
    }
}
