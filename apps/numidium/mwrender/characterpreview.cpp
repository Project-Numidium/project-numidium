#include "characterpreview.hpp"

#include <cmath>

#include <osg/BlendFunc>
#include <osg/Camera>
#include <osg/Fog>
#include <osg/PositionAttitudeTransform>
#include <osg/Texture2D>
#include <osg/ValueObject>
#include <osgUtil/IntersectionVisitor>
#include <osgUtil/UpdateVisitor>
#include <osgUtil/LineSegmentIntersector>

#include <components/debug/debuglog.hpp>
#include <components/fallback/fallback.hpp>
#include <components/myguiplatform/myguitexture.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/resource/scenemanager.hpp>
#include <components/sceneutil/depth.hpp>
#include <components/sceneutil/fog.hpp>
#include <components/sceneutil/lightmanager.hpp>
#include <components/sceneutil/material.hpp>
#include <components/sceneutil/nodecallback.hpp>
#include <components/settings/values.hpp>

#include "../mwworld/class.hpp"
#include "../mwworld/inventorystore.hpp"

#include "../mwmechanics/actorutil.hpp"
#include "../mwmechanics/weapontype.hpp"

#include "npcanimation.hpp"
#include "util.hpp"
#include "vismask.hpp"

namespace MWRender
{

    class DrawOnceCallback : public SceneUtil::NodeCallback<DrawOnceCallback>
    {
    public:
        DrawOnceCallback(osg::Node* subgraph)
            : mRendered(false)
            , mLastRenderedFrame(0)
            , mSubgraph(subgraph)
        {
        }

        void operator()(osg::Node* node, osg::NodeVisitor* nv)
        {
            if (!mRendered)
            {
                mRendered = true;

                mLastRenderedFrame = nv->getTraversalNumber();

                osg::ref_ptr<osg::FrameStamp> previousFramestamp = const_cast<osg::FrameStamp*>(nv->getFrameStamp());
                osg::FrameStamp* fs = new osg::FrameStamp(*previousFramestamp);
                fs->setSimulationTime(mTime);

                nv->setFrameStamp(fs);

                // Advance the separate preview graph before evaluating camera callbacks.
                mSubgraph->accept(*nv);
                traverse(node, nv);

                nv->setFrameStamp(previousFramestamp);
            }
            else
            {
                node->setNodeMask(0);
            }
        }

        double mTime = 0;
        void redrawNextFrame() { mRendered = false; }
        bool needsRedraw() const { return !mRendered; }

        unsigned int getLastRenderedFrame() const { return mLastRenderedFrame; }

    private:
        bool mRendered;
        unsigned int mLastRenderedFrame;
        osg::ref_ptr<osg::Node> mSubgraph;
    };

    // Set up alpha blending mode to avoid issues caused by transparent objects writing onto the alpha value of the FBO
    // This makes the RTT have premultiplied alpha, though, so the source blend factor must be GL_ONE when it's applied
    class SetUpBlendVisitor : public osg::NodeVisitor
    {
    public:
        SetUpBlendVisitor()
            : osg::NodeVisitor(TRAVERSE_ALL_CHILDREN)
        {
        }

        void apply(osg::Node& node) override
        {
            if (osg::ref_ptr<osg::StateSet> stateset = node.getStateSet())
            {
                osg::ref_ptr<osg::StateSet> newStateSet;
                if (stateset->getAttribute(osg::StateAttribute::BLENDFUNC)
                    || stateset->getBinNumber() == osg::StateSet::TRANSPARENT_BIN)
                {
                    osg::BlendFunc* blendFunc
                        = static_cast<osg::BlendFunc*>(stateset->getAttribute(osg::StateAttribute::BLENDFUNC));

                    if (blendFunc)
                    {
                        newStateSet = new osg::StateSet(*stateset, osg::CopyOp::SHALLOW_COPY);
                        node.setStateSet(newStateSet);
                        osg::ref_ptr<osg::BlendFunc> newBlendFunc = new osg::BlendFunc(*blendFunc);
                        newStateSet->setAttribute(newBlendFunc, osg::StateAttribute::ON);
                        // I *think* (based on some by-hand maths) that the RGB and dest alpha factors are unchanged,
                        // and only dest determines source alpha factor This has the benefit of being idempotent if we
                        // assume nothing used glBlendFuncSeparate before we touched it
                        if (blendFunc->getDestination() == osg::BlendFunc::ONE_MINUS_SRC_ALPHA)
                            newBlendFunc->setSourceAlpha(osg::BlendFunc::ONE);
                        else if (blendFunc->getDestination() == osg::BlendFunc::ONE)
                            newBlendFunc->setSourceAlpha(osg::BlendFunc::ZERO);
                        // Other setups barely exist in the wild and aren't worth supporting as they're not equippable
                        // gear
                        else
                            Log(Debug::Info) << "Unable to adjust blend mode for character preview. Source factor 0x"
                                             << std::hex << blendFunc->getSource() << ", destination factor 0x"
                                             << blendFunc->getDestination() << std::dec;
                    }
                }
                if (stateset->getMode(GL_BLEND) & osg::StateAttribute::ON)
                {
                    if (!newStateSet)
                    {
                        newStateSet = new osg::StateSet(*stateset, osg::CopyOp::SHALLOW_COPY);
                        node.setStateSet(newStateSet);
                    }
                    newStateSet->setDefine("FORCE_OPAQUE", "0", osg::StateAttribute::ON);
                }
            }
            traverse(node);
        }
    };

    // A preview owns an isolated scene and a texture identity for the presenter.
    // Only picking needs a CPU camera. No graphics context or framebuffer is attached.
    class PreviewNode final : public osg::Node
    {
    public:
        PreviewNode(int width, int height)
            : mAspectRatio(static_cast<float>(width) / static_cast<float>(height))
        {
            mTexture->setTextureSize(width, height);
            mTexture->setInternalFormat(GL_RGBA);
            mPickingCamera->setReferenceFrame(osg::Camera::ABSOLUTE_RF);
            mPickingCamera->setViewport(0, 0, width, height);
            mPickingCamera->addChild(mGroup);
        }

        osg::Matrix projection() const
        {
            return mProjection.value_or(osg::Matrix::perspective(fovYDegrees, mAspectRatio, znear, zfar));
        }

        void addChild(osg::Node* node) { mGroup->addChild(node); }

        osg::ref_ptr<osg::Texture2D> mTexture = new osg::Texture2D;
        osg::ref_ptr<osg::Camera> mPickingCamera = new osg::Camera;
        void setViewMatrix(const osg::Matrixf& viewMatrix) { mViewMatrix = viewMatrix; }

        osg::ref_ptr<osg::Group> mGroup = new osg::Group;
        osg::Matrixf mViewMatrix;
        std::optional<osg::Matrix> mProjection;
        osg::Vec4f mClear;
        osg::ref_ptr<SceneUtil::LightManager> mLights;
        float mAspectRatio;

        static constexpr float fovYDegrees = 12.3f;
        static constexpr float znear = 4.0f;
        static constexpr float zfar = 10000.f;
    };

    CharacterPreview::CharacterPreview(osg::Group* parent, Resource::ResourceSystem* resourceSystem,
        const MWWorld::Ptr& character, int sizeX, int sizeY, const osg::Vec3f& position, const osg::Vec3f& lookAt)
        : PreviewScene(parent, resourceSystem, sizeX, sizeY)
        , mPosition(position)
        , mLookAt(lookAt)
        , mCharacter(character)
    {
        mNode = new osg::PositionAttitudeTransform;
        root().addChild(mNode);
        mCharacter.mCell = nullptr;
    }

    PreviewScene::PreviewScene(osg::Group* parent, Resource::ResourceSystem* resourceSystem, int sizeX, int sizeY)
        : mParent(parent)
        , mResourceSystem(resourceSystem)
        , mSizeX(sizeX)
        , mSizeY(sizeY)
    {
        mTextureStateSet = new osg::StateSet;
        mTextureStateSet->setAttribute(new osg::BlendFunc(osg::BlendFunc::ONE, osg::BlendFunc::ONE_MINUS_SRC_ALPHA));

        mPreview = new PreviewNode(sizeX, sizeY);
        mPreview->setNodeMask(Mask_RenderToTexture);

        osg::ref_ptr<SceneUtil::LightManager> lightManager = new SceneUtil::LightManager(
            SceneUtil::LightSettings{
                .mClusteredLighting = Settings::shaders().mClusteredLighting,
                .mMaxLights = Settings::shaders().mMaxLights,
                .mMaximumLightDistance = Settings::shaders().mMaximumLightDistance,
                .mLightFadeStart = Settings::shaders().mLightFadeStart,
                .mLightRadiusMultiplier = Settings::shaders().mLightRadiusMultiplier,
                .mClusteredGridSize = { 1, 1, 1 },
                .mClusteredWorkGroupSize = 1,
            },
            resourceSystem);
        osg::ref_ptr<osg::StateSet> stateset = lightManager->getOrCreateStateSet();
        stateset->setDefine("FORCE_OPAQUE", "1", osg::StateAttribute::ON);
        stateset->setMode(GL_NORMALIZE, osg::StateAttribute::ON);
        stateset->setMode(GL_CULL_FACE, osg::StateAttribute::ON);
        osg::ref_ptr<SceneUtil::Material> defaultMat(new SceneUtil::Material);
        defaultMat->updateStateSet(stateset);
        stateset->setAttribute(defaultMat);


        SceneUtil::disableFog(*stateset, osg::StateAttribute::ON | osg::StateAttribute::OVERRIDE);

        // TODO: Clean up this mess of loose uniforms that shaders depend on.
        // turn off sky blending
        stateset->addUniform(new osg::Uniform("far", 10000000.0f));
        stateset->addUniform(new osg::Uniform("near", PreviewNode::znear));
        stateset->addUniform(new osg::Uniform("skyBlendingStart", 8000000.0f));
        stateset->addUniform(
            new osg::Uniform("screenRes", osg::Vec2f{ static_cast<float>(sizeX), static_cast<float>(sizeY) }));
        stateset->addUniform(new osg::Uniform("alpha", 1.f));
        stateset->addUniform(new osg::Uniform("actorFade", 1.f));

        osg::ref_ptr<osg::Texture2D> dummyTexture = new osg::Texture2D();
        dummyTexture->setWrap(osg::Texture::WRAP_S, osg::Texture::CLAMP_TO_EDGE);
        dummyTexture->setWrap(osg::Texture::WRAP_T, osg::Texture::CLAMP_TO_EDGE);
        dummyTexture->setInternalFormat(GL_DEPTH_COMPONENT);
        dummyTexture->setTextureSize(1, 1);
        // This might clash with a shadow map, so make sure it doesn't cast shadows
        dummyTexture->setShadowComparison(true);
        dummyTexture->setShadowCompareFunc(osg::Texture::ShadowCompareFunc::ALWAYS);
        stateset->setTextureAttribute(7, dummyTexture, osg::StateAttribute::ON);

        auto light = std::make_shared<SceneUtil::Light>();
        float diffuseR = Fallback::Map::getFloat("Inventory_DirectionalDiffuseR");
        float diffuseG = Fallback::Map::getFloat("Inventory_DirectionalDiffuseG");
        float diffuseB = Fallback::Map::getFloat("Inventory_DirectionalDiffuseB");
        float ambientR = Fallback::Map::getFloat("Inventory_DirectionalAmbientR");
        float ambientG = Fallback::Map::getFloat("Inventory_DirectionalAmbientG");
        float ambientB = Fallback::Map::getFloat("Inventory_DirectionalAmbientB");
        float azimuth = osg::DegreesToRadians(Fallback::Map::getFloat("Inventory_DirectionalRotationX"));
        float altitude = osg::DegreesToRadians(Fallback::Map::getFloat("Inventory_DirectionalRotationY"));
        float positionX = -std::cos(azimuth) * std::sin(altitude);
        float positionY = std::sin(azimuth) * std::sin(altitude);
        float positionZ = std::cos(altitude);
        light->setPosition(osg::Vec4(positionX, positionY, positionZ, 0.0));
        light->setDiffuse(osg::Vec4(diffuseR, diffuseG, diffuseB, 1));
        light->setAmbient(osg::Vec4(ambientR, ambientG, ambientB, 1));
        light->setSpecular(osg::Vec4(0, 0, 0, 0));
        light->setConstantAttenuation(1.f);
        light->setLinearAttenuation(0.f);
        light->setQuadraticAttenuation(0.f);
        lightManager->setSunlight(std::move(light));

        mPreview->addChild(lightManager);

        mPreview->mLights = lightManager;

        mDrawOnceCallback = new DrawOnceCallback(mPreview->mGroup);
        mPreview->addUpdateCallback(mDrawOnceCallback);

        mParent->addChild(mPreview);
    }

    CharacterPreview::~CharacterPreview()
    {
        // The script's scene graph can outlive the render target when it is resized.
        if (mNode->getNumParents())
            mNode->getParent(0)->removeChild(mNode);
    }

    osg::Group& PreviewScene::root()
    {
        return *mPreview->mLights;
    }

    void CharacterPreview::attachTo(osg::Group& parent)
    {
        root().removeChild(mNode);
        parent.addChild(mNode);
    }

    void PreviewScene::configure(const ViewSettings& settings, double time)
    {
        auto& node = *mPreview;
        const float aspect = node.mAspectRatio;
        const double n = settings.mNear;
        const double f = settings.mFar;
        node.setViewMatrix(osg::Matrixf::lookAt(settings.mPosition, settings.mTarget, settings.mUp));
        node.mClear = settings.mBackground;
        node.mClear.x() *= node.mClear.a();
        node.mClear.y() *= node.mClear.a();
        node.mClear.z() *= node.mClear.a();
        if (settings.mOrthographic)
        {
            const double h = settings.mOrthoHeight * .5;
            const double w = h * aspect;
            node.mProjection = osg::Matrix::ortho(-w, w, -h, h, n, f);
        }
        else
        {
            node.mProjection = osg::Matrix::perspective(settings.mFov, aspect, n, f);
        }
        root().getOrCreateStateSet()->getUniform("near")->set(settings.mNear);
        auto light = node.mLights->getSunlight();
        light->setPosition(osg::Vec4f(settings.mDirection, 0));
        light->setDiffuse(settings.mDiffuse);
        light->setAmbient(settings.mAmbient);
        mDrawOnceCallback->mTime = time;
        redraw();
    }

    void PreviewScene::updateIfDirty(osg::FrameStamp* stamp)
    {
        // CLIENT can change a preview after the viewer update. Keep the skeleton and
        // its head-following camera on the same pose before this frame is culled.
        if (!mDrawOnceCallback->needsRedraw())
            return;

        osgUtil::UpdateVisitor update;
        update.setFrameStamp(stamp);
        update.setTraversalNumber(stamp->getFrameNumber());
        mPreview->accept(update);
    }

    PreviewScene::~PreviewScene()
    {
        mParent->removeChild(mPreview);
    }

    int PreviewScene::getTextureWidth() const
    {
        return mSizeX;
    }

    int PreviewScene::getTextureHeight() const
    {
        return mSizeY;
    }

    void CharacterPreview::setBlendMode()
    {
        prepareModel(*mNode);
    }

    void PreviewScene::prepareModel(osg::Node& node)
    {
        SetUpBlendVisitor visitor;
        node.accept(visitor);
    }

    void CharacterPreview::onSetup()
    {
        setBlendMode();
    }

    namespace
    {
        // Texture ownership stays with the UI. A resized or closed scene invalidates the link.
        struct PreviewLink final : osg::Referenced
        {
            osg::observer_ptr<PreviewNode> mNode;
        };
    }

    std::optional<PreviewView> describePreview(osg::Texture2D& texture)
    {
        const auto* link = dynamic_cast<const PreviewLink*>(texture.getUserData());
        if (!link || !link->mNode.valid())
            return std::nullopt;
        auto& node = *link->mNode;
        const auto light = node.mLights->getSunlight();
        const auto projection = node.projection();
        return PreviewView{ node.mGroup.get(), node.mViewMatrix, osg::Matrixf(projection),
            node.mProjection ? node.mClear : osg::Vec4f(), light->getAmbient(), light->getDiffuse(),
            light->getPosition(), static_cast<unsigned>(node.mTexture->getTextureWidth()),
            static_cast<unsigned>(node.mTexture->getTextureHeight()) };
    }

    std::unique_ptr<MyGUI::ITexture> PreviewScene::makeGuiTexture()
    {
        auto* texture = mPreview->mTexture.get();
        if (!texture->getUserData())
        {
            osg::ref_ptr<PreviewLink> link = new PreviewLink;
            link->mNode = mPreview;
            texture->setUserData(link);
        }
        return std::make_unique<MyGUIPlatform::OSGTexture>(texture, mTextureStateSet);
    }

    void CharacterPreview::rebuild()
    {
        mAnimation = nullptr;

        mAnimation = std::make_unique<NpcAnimation>(mCharacter, mNode, mResourceSystem, true,
            (renderHeadOnly() ? NpcAnimation::VM_HeadOnly : NpcAnimation::VM_Normal));

        onSetup();

        redraw();
    }

    void PreviewScene::redraw()
    {
        mPreview->setNodeMask(Mask_RenderToTexture);
        mDrawOnceCallback->redrawNextFrame();
    }

    // --------------------------------------------------------------------------------------------------

    InventoryPreview::InventoryPreview(osg::Group* parent, Resource::ResourceSystem* resourceSystem,
        const MWWorld::Ptr& character, int width, int height)
        : CharacterPreview(
              parent, resourceSystem, character, width, height, osg::Vec3f(0, 700, 71), osg::Vec3f(0, 0, 71))
    {
    }

    void InventoryPreview::setViewport(int sizeX, int sizeY)
    {
        sizeX = std::max(sizeX, 0);
        sizeY = std::max(sizeY, 0);

        mViewport = new osg::Viewport(0, 0, std::min(mSizeX, sizeX), std::min(mSizeY, sizeY));

        redraw();
    }

    void InventoryPreview::update(unsigned hiddenSlots)
    {
        if (!mAnimation.get())
            return;

        mAnimation->showWeapons(true);
        mAnimation->updateParts(hiddenSlots);

        MWWorld::InventoryStore& inv = mCharacter.getClass().getInventoryStore(mCharacter);
        MWWorld::ContainerStoreIterator iter = inv.getSlot(MWWorld::InventoryStore::Slot_CarriedRight);
        std::string groupname = "inventoryhandtohand";
        bool showCarriedLeft = true;
        if (iter != inv.end() && !(hiddenSlots & (1u << MWWorld::InventoryStore::Slot_CarriedRight)))
        {
            groupname = "inventoryweapononehand";
            if (iter->getType() == ESM::Weapon::sRecordId)
            {
                MWWorld::LiveCellRef<ESM::Weapon>* ref = iter->get<ESM::Weapon>();
                const ESM::RefId type = ref->mBase->mData.mType;
                const ESM::WeaponType* weaponInfo = MWMechanics::getWeaponType(type);
                showCarriedLeft = !(weaponInfo->mFlags & ESM::WeaponType::TwoHanded);

                std::string inventoryGroup = weaponInfo->mLongGroup;
                inventoryGroup = "inventory" + inventoryGroup;

                // We still should use one-handed animation as fallback
                if (mAnimation->hasAnimation(inventoryGroup))
                    groupname = std::move(inventoryGroup);
                else
                {
                    static const std::string oneHandFallback
                        = "inventory" + MWMechanics::getWeaponType(ESM::WeaponType::LongBladeOneHand)->mLongGroup;
                    static const std::string twoHandFallback
                        = "inventory" + MWMechanics::getWeaponType(ESM::WeaponType::LongBladeTwoHand)->mLongGroup;

                    // For real two-handed melee weapons use 2h swords animations as fallback, otherwise use the 1h ones
                    if (weaponInfo->mFlags & ESM::WeaponType::TwoHanded
                        && weaponInfo->mWeaponClass == ESM::WeaponType::Melee)
                        groupname = twoHandFallback;
                    else
                        groupname = oneHandFallback;
                }
            }
        }

        showCarriedLeft = showCarriedLeft && !(hiddenSlots & (1u << MWWorld::InventoryStore::Slot_CarriedLeft));
        mAnimation->showCarriedLeft(showCarriedLeft);

        mCurrentAnimGroup = std::move(groupname);
        mAnimation->play(mCurrentAnimGroup, 1, BlendMask::BlendMask_All, false, 1.0f, "start", "stop", 0.0f, 0);

        MWWorld::ConstContainerStoreIterator torch = inv.getSlot(MWWorld::InventoryStore::Slot_CarriedLeft);
        if (torch != inv.end() && torch->getType() == ESM::Light::sRecordId && showCarriedLeft)
        {
            if (!mAnimation->getInfo("torch"))
                mAnimation->play("torch", 2, BlendMask::BlendMask_LeftArm, false, 1.0f, "start", "stop", 0.0f,
                    std::numeric_limits<uint32_t>::max(), true);
        }
        else if (mAnimation->getInfo("torch"))
            mAnimation->disable("torch");

        mAnimation->runAnimation(0.0f);

        setBlendMode();

        redraw();
    }

    int InventoryPreview::getSlotSelected(int posX, int posY)
    {
        if (!mViewport)
            return -1;
        double projX = (posX / mViewport->width()) * 2 - 1;
        double projY = (posY / mViewport->height()) * 2 - 1;
        const auto hit = pick(projX, projY);
        return hit ? slotForPath(hit->mPath) : -1;
    }

    int CharacterPreview::slotForPath(const osg::NodePath& path) const
    {
        return mAnimation ? mAnimation->getSlot(path) : -1;
    }

    std::optional<SceneHit> PreviewScene::pick(double projX, double projY)
    {
        // With Intersector::WINDOW, the intersection ratios are slightly inaccurate. Seems to be a
        // precision issue - compiling with OSG_USE_FLOAT_MATRIX=0, Intersector::WINDOW works ok.
        // Using Intersector::PROJECTION results in better precision because the start/end points and the model matrices
        // don't go through as many transformations.
        osg::ref_ptr<osgUtil::LineSegmentIntersector> intersector(
            new osgUtil::LineSegmentIntersector(osgUtil::Intersector::PROJECTION, projX, projY));

        intersector->setIntersectionLimit(osgUtil::LineSegmentIntersector::LIMIT_NEAREST);
        osgUtil::IntersectionVisitor visitor(intersector);
        visitor.setTraversalMode(osg::NodeVisitor::TRAVERSE_ACTIVE_CHILDREN);
        // Set the traversal number from the last draw, so that the frame switch used for RigGeometry double buffering
        // works correctly
        visitor.setTraversalNumber(mDrawOnceCallback->getLastRenderedFrame());

        // Picking must also work before any render traversal has applied the view.
        auto* camera = mPreview->mPickingCamera.get();
        camera->setViewMatrix(mPreview->mViewMatrix);
        camera->setProjectionMatrix(mPreview->projection());
        camera->accept(visitor);

        if (intersector->containsIntersections())
        {
            osgUtil::LineSegmentIntersector::Intersection intersection = intersector->getFirstIntersection();
            return SceneHit{ intersection.nodePath, intersection.getWorldIntersectPoint(),
                intersection.getWorldIntersectNormal() };
        }
        return std::nullopt;
    }

    void InventoryPreview::updatePtr(const MWWorld::Ptr& ptr)
    {
        mCharacter = MWWorld::Ptr(ptr.getBase(), nullptr);
    }

    void InventoryPreview::onSetup()
    {
        CharacterPreview::onSetup();
        osg::Vec3f scale(1.f, 1.f, 1.f);
        mCharacter.getClass().adjustScale(mCharacter, scale, true);

        mNode->setScale(scale);

        auto viewMatrix = osg::Matrixf::lookAt(mPosition * scale.z(), mLookAt * scale.z(), osg::Vec3f(0, 0, 1));
        mPreview->setViewMatrix(viewMatrix);
    }

    // --------------------------------------------------------------------------------------------------

    RaceSelectionPreview::RaceSelectionPreview(osg::Group* parent, Resource::ResourceSystem* resourceSystem)
        : CharacterPreview(
              parent, resourceSystem, MWMechanics::getPlayer(), 512, 512, osg::Vec3f(0, 125, 8), osg::Vec3f(0, 0, 8))
        , mBase(*mCharacter.get<ESM::NPC>()->mBase)
        , mRef(ESM::makeBlankCellRef(), &mBase)
        , mPitchRadians(osg::DegreesToRadians(6.f))
    {
        mCharacter = MWWorld::Ptr(&mRef, nullptr);
    }

    RaceSelectionPreview::~RaceSelectionPreview() {}

    void RaceSelectionPreview::setAngle(float angleRadians)
    {
        mNode->setAttitude(osg::Quat(mPitchRadians, osg::Vec3(1, 0, 0)) * osg::Quat(angleRadians, osg::Vec3(0, 0, 1)));
        redraw();
    }

    void RaceSelectionPreview::setPrototype(const ESM::NPC& proto)
    {
        mBase = proto;
        mBase.mId = ESM::RefId::stringRefId("Player");
        rebuild();
    }

    class UpdateCameraCallback : public SceneUtil::NodeCallback<UpdateCameraCallback, PreviewNode*>
    {
    public:
        UpdateCameraCallback(
            osg::ref_ptr<const osg::Node> nodeToFollow, const osg::Vec3& posOffset, const osg::Vec3& lookAtOffset)
            : mNodeToFollow(std::move(nodeToFollow))
            , mPosOffset(posOffset)
            , mLookAtOffset(lookAtOffset)
        {
        }

        void operator()(PreviewNode* node, osg::NodeVisitor* nv)
        {
            // Update keyframe controllers in the scene graph first...
            traverse(node, nv);

            // Now update camera utilizing the updated head position
            osg::NodePathList nodepaths = mNodeToFollow->getParentalNodePaths();
            if (nodepaths.empty())
                return;
            osg::Matrix worldMat = osg::computeLocalToWorld(nodepaths[0]);
            osg::Vec3 headOffset = worldMat.getTrans();

            auto viewMatrix
                = osg::Matrixf::lookAt(headOffset + mPosOffset, headOffset + mLookAtOffset, osg::Vec3(0, 0, 1));
            node->setViewMatrix(viewMatrix);
        }

    private:
        osg::ref_ptr<const osg::Node> mNodeToFollow;
        osg::Vec3 mPosOffset;
        osg::Vec3 mLookAtOffset;
    };

    void RaceSelectionPreview::onSetup()
    {
        CharacterPreview::onSetup();
        mAnimation->play("idle", 1, BlendMask::BlendMask_All, false, 1.0f, "start", "stop", 0.0f, 0);
        mAnimation->runAnimation(0.f);

        // attach camera to follow the head node
        if (mUpdateCameraCallback)
            mPreview->removeUpdateCallback(mUpdateCameraCallback);

        const osg::Node* head = mAnimation->getNode("Bip01 Head");
        if (head)
        {
            mUpdateCameraCallback = new UpdateCameraCallback(head, mPosition, mLookAt);
            mPreview->addUpdateCallback(mUpdateCameraCallback);
        }
        else
            Log(Debug::Error) << "Error: Bip01 Head node not found";
    }

}
