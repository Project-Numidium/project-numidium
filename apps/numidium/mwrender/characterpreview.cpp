#include "characterpreview.hpp"

#include <cmath>

#include <osg/PositionAttitudeTransform>
#include <osg/Texture2D>
#include <osg/ValueObject>
#include <osgUtil/UpdateVisitor>

#include <components/debug/debuglog.hpp>
#include <components/fallback/fallback.hpp>
#include <components/misc/convert.hpp>
#include <components/myguiplatform/myguitexture.hpp>
#include <components/render/hierarchy.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/resource/scenemanager.hpp>
#include <components/sceneutil/frameextractor.hpp>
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

    // The presenter owns the preview render target. This node schedules the isolated animation update.
    class PreviewNode final : public osg::Node
    {
    public:
        PreviewNode(int width, int height)
            : mAspectRatio(static_cast<float>(width) / static_cast<float>(height))
        {
            mTexture->setTextureSize(width, height);
            mTexture->setInternalFormat(GL_RGBA);
            mSource->setRoot(*mGroup);
        }

        osg::Matrix projection() const
        {
            return mProjection.value_or(osg::Matrix::perspective(fovYDegrees, mAspectRatio, znear, zfar));
        }

        void addChild(osg::Node* node) { mGroup->addChild(node); }

        osg::ref_ptr<osg::Texture2D> mTexture = new osg::Texture2D;
        std::shared_ptr<SceneUtil::SceneBinding> mSource = std::make_shared<SceneUtil::SceneBinding>();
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
        osg::ref_ptr<SceneUtil::Material> defaultMat(new SceneUtil::Material);
        defaultMat->updateStateSet(stateset);
        stateset->setAttribute(defaultMat);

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
        using Misc::Convert::toGlm;
        return PreviewView{ node.mSource, toGlm(node.mViewMatrix), toGlm(osg::Matrixf(projection)),
            toGlm(node.mProjection ? node.mClear : osg::Vec4f()), toGlm(light->getAmbient()),
            toGlm(light->getDiffuse()), toGlm(light->getPosition()),
            static_cast<unsigned>(node.mTexture->getTextureWidth()),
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
        return std::make_unique<MyGUIPlatform::OSGTexture>(texture, MyGUIPlatform::Blend::Premultiplied);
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
        const auto inverse = glm::inverse(Misc::Convert::toGlmDouble(mPreview->projection())
            * glm::dmat4(Misc::Convert::toGlm(mPreview->mViewMatrix)));
        const auto unproject = [&](double z) {
            const auto point = inverse * glm::dvec4(projX, projY, z, 1.);
            return glm::dvec3(point) / point.w;
        };
        // The preview and slot picker use the same pose. Picking never advances the simulation.
        auto& source = *mPreview->mSource;
        const auto& scene = source.update(mDrawOnceCallback->getLastRenderedFrame());
        const auto hit = Render::pick(scene, unproject(-1.), unproject(1.));
        if (!hit)
            return std::nullopt;
        SceneHit result;
        for (auto index : hit->mPath)
            result.mPath.push_back(source.source(index));
        result.mPosition = Misc::Convert::toOsg(glm::vec3(hit->mPosition));
        result.mNormal = Misc::Convert::toOsg(glm::vec3(hit->mNormal));
        return result;
    }

    void InventoryPreview::updatePtr(const MWWorld::Ptr& ptr)
    {
        mCharacter = MWWorld::Ptr(ptr.getBase(), nullptr);
    }

    void InventoryPreview::onSetup()
    {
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
