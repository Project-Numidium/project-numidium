#include "interiorscene.hpp"

#include "collisiondebugdraw.hpp"
#include "vismask.hpp"

#include <cstdlib>

#include <components/debug/debuglog.hpp>
#include <components/esmloader/interior.hpp>
#include <components/esmloader/worldcontent.hpp>
#include <components/misc/convert.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/myguiplatform/uipresenter.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/resource/scenemanager.hpp>
#include <components/sceneutil/depth.hpp>
#include <components/sceneutil/lightmanager.hpp>
#include <components/sceneutil/lightutil.hpp>
#include <components/sceneutil/renderdata.hpp>
#include <components/sceneutil/shadow.hpp>
#include <components/sceneutil/stateupdater.hpp>
#include <components/sceneutil/texmat.hpp>
#include <components/settings/values.hpp>
#include <components/shader/shadermanager.hpp>

#include <osg/ClipControl>
#include <osg/MatrixTransform>
#include <osg/PositionAttitudeTransform>
#include <osgViewer/Viewer>

namespace MWRender
{
    struct InteriorScene::Impl
    {
        osgViewer::Viewer& mViewer;
        osg::ref_ptr<osg::Group> mRoot = new osg::Group;
        osg::ref_ptr<SceneUtil::LightManager> mLights;
        osg::ref_ptr<osg::Group> mActors = new osg::Group;
        InteriorPresenter* mPresenter = nullptr;
        std::shared_ptr<InteriorLayer> mLayer;
        osg::ref_ptr<SceneUtil::SharedUniformStateUpdater> mShared = new SceneUtil::SharedUniformStateUpdater(0);
        osg::ref_ptr<SceneUtil::PerViewUniformStateUpdater> mView;
        std::map<std::uint32_t, osg::ref_ptr<osg::PositionAttitudeTransform>> mObjects;
        struct Link
        {
            osg::MatrixTransform* mNode;
            osg::NodePath mParents;
            osg::Matrix mBind;
            unsigned mIndex;
        };
        std::map<std::uint32_t, std::vector<Link>> mLinks;

        void bind(std::vector<Link>& links, osg::NodePath& parents, osg::Node& node,
            std::span<const Physics::RigidState> parts)
        {
            unsigned index = 0;
            if (auto* transform = dynamic_cast<osg::MatrixTransform*>(&node); transform
                && node.getUserValue("recordIndex", index)
                && std::ranges::find(parts, index, &Physics::RigidState::mNode) != parts.end())
            {
                // Store the model-space rest transform. A parent link may also move this frame.
                const osg::NodePath model(parents.begin() + 1, parents.end());
                links.push_back(
                    { transform, parents, transform->getMatrix() * osg::computeLocalToWorld(model), index });
            }
            if (auto* group = node.asGroup())
            {
                parents.push_back(group);
                for (unsigned i = 0; i < group->getNumChildren(); ++i)
                    bind(links, parents, *group->getChild(i), parts);
                parents.pop_back();
            }
        }

        osg::Matrix mPreviousView;
        osg::Matrix mPreviousProjection;
        osg::Camera::ComputeNearFarMode mPreviousMode{};
        double mPreviousDepth = 1;
        std::unique_ptr<DebugDrawer> mDebug;

        Impl(osgViewer::Viewer& viewer, Resource::ResourceSystem& resources, std::string_view normalMapPattern)
            : mViewer(viewer)
            , mLights(new SceneUtil::LightManager(
                  SceneUtil::LightSettings{ .mMaxLights = Settings::shaders().mMaxLights }, &resources))
            , mView(new SceneUtil::PerViewUniformStateUpdater(resources.getSceneManager()))
        {
            auto& models = *resources.getSceneManager();
            models.setParticleSystemMask(Mask_ParticleSystem);
            models.setAutoUseNormalMaps(!normalMapPattern.empty());
            models.setNormalMapPattern(std::string(normalMapPattern));
            mLights->setLightingMask(Mask_Lighting);
            const bool reversed = SceneUtil::AutoDepth::isReversed();
            auto defines = Shader::getDefaultDefines();
            defines.merge(SceneUtil::ShadowManager::getShadowsDisabledDefines());
            for (const auto& [key, value] : mLights->getLightDefines())
                defines[key] = value;
            defines["reverseZ"] = reversed ? "1" : "0";
            defines["forcePPL"] = "1";
            defines["classicFalloff"] = "0";
            models.getShaderManager().setGlobalDefines(defines);

            mRoot->setName("Interior scene");
            mRoot->setNodeMask(Mask_Scene);
            mRoot->addChild(mLights);
            mRoot->addUpdateCallback(mShared);
            mRoot->addCullCallback(mView);
            auto& state = *mRoot->getOrCreateStateSet();
            SceneUtil::initTexMatForStateSet(state);
            state.setMode(GL_ALPHA_TEST, osg::StateAttribute::OFF);
            state.setMode(GL_LIGHTING, osg::StateAttribute::OFF | osg::StateAttribute::OVERRIDE);
            state.setAttributeAndModes(new SceneUtil::AutoDepth, osg::StateAttribute::ON);
            if (reversed)
                state.setAttributeAndModes(
                    new osg::ClipControl(osg::ClipControl::LOWER_LEFT, osg::ClipControl::ZERO_TO_ONE),
                    osg::StateAttribute::ON);
            state.addUniform(new osg::Uniform("distortionStrength", 0.f));
            state.addUniform(new osg::Uniform("alpha", 1.f));
            state.addUniform(new osg::Uniform("actorFade", 1.f));
        }

        osg::PositionAttitudeTransform* place(std::uint32_t id, const ESM::Position& pos, float scale)
        {
            auto& node = mObjects[id];
            if (!node)
            {
                node = new osg::PositionAttitudeTransform;
                node->setPosition(pos.asVec3());
                node->setAttitude(Misc::Convert::makeOsgQuat(pos));
                node->setScale({ scale, scale, scale });
                node->setNodeMask(Mask_Object);
                node->addCullCallback(new SceneUtil::LightListCallback);
                mLights->addChild(node);
            }
            return node.get();
        }
    };

    InteriorScene::InteriorScene(osgViewer::Viewer& viewer, Resource::ResourceSystem& resources,
        const EsmLoader::CellContent& cell, const EsmLoader::Interior& interior, std::string_view normalMapPattern)
        : mImpl(std::make_unique<Impl>(viewer, resources, normalMapPattern))
    {
        if (auto* context = viewer.getCamera()->getGraphicsContext())
            mImpl->mPresenter = dynamic_cast<InteriorPresenter*>(MyGUIPlatform::UiPresenter::get(context));
        if (mImpl->mPresenter)
            mImpl->mLayer = mImpl->mPresenter->prepareInterior(resources, cell, interior, normalMapPattern);
        mImpl->mLights->addChild(mImpl->mActors);
        auto sun = std::make_shared<SceneUtil::Light>();
        sun->setAmbient(SceneUtil::toOsg(interior.mAmbient));
        sun->setDiffuse(SceneUtil::toOsg(interior.mDirectional));
        sun->setConstantAttenuation(1);
        const osg::Quat orientation(osg::DegreesToRadians(interior.mElevation), osg::Vec3f(1, 0, 0),
            osg::DegreesToRadians(interior.mAzimuth), osg::Vec3f(0, 0, -1), 0, osg::Vec3f(0, 1, 0));
        sun->setPosition(osg::Vec4f(orientation * osg::Vec3f(0, 1, 0), 0));
        mImpl->mLights->setSunlight(sun);
        osg::ref_ptr<SceneUtil::StateUpdater> state = new SceneUtil::StateUpdater;
        state->setAmbientColor(SceneUtil::toOsg(interior.mAmbient));
        state->setFogColor(SceneUtil::toOsg(interior.mFog));
        state->setFogStart(interior.mFogNear);
        state->setFogEnd(interior.mFogFar > interior.mFogNear ? interior.mFogFar : 1e6f);
        mImpl->mLights->addUpdateCallback(state);

        if (!mImpl->mLayer)
        {
            for (const auto& placement : cell.mPlacements)
            {
                const auto path = Misc::ResourceHelpers::correctMeshPath(placement.mModel);
                auto* node = mImpl->place(placement.mId, placement.mPosition, placement.mScale);
                resources.getSceneManager()->getInstance(path, node);
            }
        }
        std::size_t lights = 0;
        for (const auto& source : interior.mLights)
        {
            if (source.mLight.mOffDefault || source.mLight.mRadius <= 0)
                continue;
            SceneUtil::addLight(mImpl->place(source.mId, source.mPosition, 1), source.mLight, Mask_Lighting, false);
            ++lights;
        }
        if (!mImpl->mLayer && std::getenv("NUMIDIUM_DEBUG_COLLISION"))
        {
            mImpl->mDebug = std::make_unique<DebugDrawer>(mImpl->mRoot);
            mImpl->mDebug->setDebugMode(true);
        }
        Log(Debug::Info) << "Prepared interior " << cell.mCellName << " with " << cell.mPlacements.size()
                         << " models and " << lights << " lights";
    }

    void InteriorScene::drawCollision(const Physics::Scene& scene)
    {
        if (mImpl->mLayer)
            mImpl->mLayer->drawCollision(scene);
        if (mImpl->mDebug)
            mImpl->mDebug->draw(scene.debugQueries(), {});
    }

    osg::Group& InteriorScene::actorRoot()
    {
        return *mImpl->mActors;
    }

    void InteriorScene::attach()
    {
        auto& viewer = mImpl->mViewer;
        auto& camera = *viewer.getCamera();
        if (mImpl->mRoot->getNumParents())
            throw std::logic_error("Interior scene already attached");
        mImpl->mPreviousView = camera.getViewMatrix();
        mImpl->mPreviousProjection = camera.getProjectionMatrix();
        mImpl->mPreviousMode = camera.getComputeNearFarMode();
        mImpl->mPreviousDepth = camera.getClearDepth();
        if (mImpl->mLayer)
            mImpl->mPresenter->showInterior(mImpl->mLayer);
        viewer.getSceneData()->asGroup()->addChild(mImpl->mRoot);
        camera.setComputeNearFarMode(osg::CullSettings::DO_NOT_COMPUTE_NEAR_FAR);
        SceneUtil::setCameraClearDepth(&camera);
    }

    InteriorScene::~InteriorScene()
    {
        if (!mImpl->mRoot->getNumParents())
            return;
        mImpl->mRoot->getParent(0)->removeChild(mImpl->mRoot);
        auto& camera = *mImpl->mViewer.getCamera();
        camera.setViewMatrix(mImpl->mPreviousView);
        camera.setProjectionMatrix(mImpl->mPreviousProjection);
        camera.setComputeNearFarMode(mImpl->mPreviousMode);
        camera.setClearDepth(mImpl->mPreviousDepth);
        Log(Debug::Verbose) << "Detached interior scene";
    }

    void InteriorScene::update(std::uint32_t id, bool enabled, const Physics::Transform& transform)
    {
        if (mImpl->mLayer)
            mImpl->mLayer->update(id, enabled, transform);
        const auto it = mImpl->mObjects.find(id);
        if (it == mImpl->mObjects.end())
            return;
        auto& node = *it->second;
        const auto& [x, y, z] = transform.mPosition;
        const auto& q = transform.mRotation;
        node.setNodeMask(enabled ? Mask_Object : 0);
        node.setPosition({ x, y, z });
        node.setAttitude({ q[0], q[1], q[2], q[3] });
    }

    void InteriorScene::updateParts(std::uint32_t id, std::span<const Physics::RigidState> parts)
    {
        if (mImpl->mLayer)
            return mImpl->mLayer->updateParts(id, parts);
        auto* root = mImpl->mObjects.at(id).get();
        auto [it, inserted] = mImpl->mLinks.try_emplace(id);
        if (inserted)
        {
            osg::NodePath parents{ root };
            for (unsigned i = 0; i < root->getNumChildren(); ++i)
                mImpl->bind(it->second, parents, *root->getChild(i), parts);
            if (it->second.size() != parts.size())
                Log(Debug::Warning) << "Bound " << it->second.size() << " of " << parts.size()
                                    << " rigid nodes for placement " << id;
        }
        for (const auto& link : it->second)
        {
            const auto& pose = std::ranges::find(parts, link.mIndex, &Physics::RigidState::mNode)->mPose;
            const auto& q = pose.mRotation;
            const auto& [x, y, z] = pose.mPosition;
            auto world = osg::Matrix::rotate(osg::Quat(q[0], q[1], q[2], q[3]));
            world.setTrans(x, y, z);
            link.mNode->setMatrix(
                link.mBind * osg::Matrix::scale(root->getScale()) * world * osg::computeWorldToLocal(link.mParents));
        }
    }

    void InteriorScene::setCamera(const Render::CameraView& view, Render::Perspective projection)
    {
        auto& camera = *mImpl->mViewer.getCamera();
        const auto& viewport = *camera.getViewport();
        projection.mWidth = static_cast<int>(viewport.width());
        projection.mHeight = static_cast<int>(viewport.height());
        if (projection.mWidth <= 0 || projection.mHeight <= 0)
            return;
        if (mImpl->mLayer)
        {
            osg::Group* roots[] = { mImpl->mActors.get() };
            mImpl->mLayer->setActors(camera, roots);
            mImpl->mLayer->setCamera(view, projection);
        }
        const auto matrices = SceneUtil::projectionMatrices(projection, SceneUtil::AutoDepth::isReversed());
        camera.setViewMatrix(SceneUtil::viewMatrix(view));
        camera.setProjectionMatrix(matrices.mCulling);
        mImpl->mView->setProjectionMatrix(matrices.mDrawing);
        mImpl->mShared->setNear(projection.mNear);
        mImpl->mShared->setFar(projection.mFar);
        mImpl->mShared->setScreenRes(static_cast<float>(projection.mWidth), static_cast<float>(projection.mHeight));
        mImpl->mShared->setPlayerPos(osg::Vec3d(view.mEye[0], view.mEye[1], view.mEye[2]));
    }
}
