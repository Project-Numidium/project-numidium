#include "characterpreview.hpp"

#include <cmath>

#include <components/render/hierarchy.hpp>
#include <osg/Texture2D>
#include <osg/ValueObject>
#include <osg/observer_ptr>

#include <components/debug/debuglog.hpp>
#include <components/fallback/fallback.hpp>
#include <components/misc/convert.hpp>
#include <components/myguiplatform/myguitexture.hpp>
#include <components/render/hierarchy.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/resource/scenemanager.hpp>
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

    class PreviewNode final : public osg::Referenced
    {
    public:
        PreviewNode(int width, int height)
            : mAspectRatio(static_cast<float>(width) / static_cast<float>(height))
        {
            mTexture->setTextureSize(width, height);
            mTexture->setInternalFormat(GL_RGBA);
            mSource->setRoots(std::span(&mGroup, 1));
        }

        osg::Matrix projection() const
        {
            return mProjection.value_or(osg::Matrix::perspective(fovYDegrees, mAspectRatio, znear, zfar));
        }


        osg::ref_ptr<osg::Texture2D> mTexture = new osg::Texture2D;
        std::shared_ptr<SceneUtil::PlacementSource> mSource = std::make_shared<SceneUtil::PlacementSource>();
        void setViewMatrix(const osg::Matrixf& viewMatrix) { mViewMatrix = viewMatrix; }

        SceneUtil::PlacementPtr mGroup = std::make_shared<SceneUtil::Placement>();
        osg::Matrixf mViewMatrix;
        std::optional<osg::Matrix> mProjection;
        osg::Vec4f mClear;
        osg::Vec4f mAmbient, mDiffuse, mDirection;
        float mAspectRatio;

        static constexpr float fovYDegrees = 12.3f;
        static constexpr float znear = 4.0f;
        static constexpr float zfar = 10000.f;
    };

    CharacterPreview::CharacterPreview(Resource::ResourceSystem* resourceSystem, const MWWorld::Ptr& character,
        int sizeX, int sizeY, const osg::Vec3f& position, const osg::Vec3f& lookAt)
        : PreviewScene(resourceSystem, sizeX, sizeY)
        , mPosition(position)
        , mLookAt(lookAt)
        , mCharacter(character)
    {
        mNode = std::make_shared<SceneUtil::Placement>();
        root().addChild(mNode);
        mCharacter.mCell = nullptr;
    }

    PreviewScene::PreviewScene(Resource::ResourceSystem* resourceSystem, int sizeX, int sizeY)
        : mResourceSystem(resourceSystem)
        , mSizeX(sizeX)
        , mSizeY(sizeY)
    {
        mPreview = new PreviewNode(sizeX, sizeY);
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
        mPreview->mDirection = osg::Vec4(positionX, positionY, positionZ, 0);
        mPreview->mAmbient = osg::Vec4(ambientR, ambientG, ambientB, 1);
        mPreview->mDiffuse = osg::Vec4(diffuseR, diffuseG, diffuseB, 1);
    }

    CharacterPreview::~CharacterPreview()
    {
        if (auto parent = mParent.lock())
            parent->removeChild(mNode);
    }

    SceneUtil::Placement& PreviewScene::root()
    {
        return *mPreview->mGroup;
    }

    void CharacterPreview::attachTo(const SceneUtil::PlacementPtr& parent)
    {
        if (auto previous = mParent.lock())
            previous->removeChild(mNode);
        else
            root().removeChild(mNode);
        parent->addChild(mNode);
        mParent = parent;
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
        node.mDirection = osg::Vec4f(settings.mDirection, 0);
        node.mDiffuse = settings.mDiffuse;
        node.mAmbient = settings.mAmbient;
        mTime = time;
        redraw();
    }

    void PreviewScene::updateIfDirty(osg::FrameStamp* stamp)
    {
        if (!mDirty)
            return;
        mDirty = false;
        mFrame = stamp->getFrameNumber();
        mPreview->mSource->sample({ mFrame, stamp->getReferenceTime(), mTime, false });
    }

    PreviewScene::~PreviewScene() = default;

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
        const auto projection = node.projection();
        using Misc::Convert::toGlm;
        return PreviewView{ node.mSource, toGlm(node.mViewMatrix), toGlm(osg::Matrixf(projection)),
            toGlm(node.mProjection ? node.mClear : osg::Vec4f()), toGlm(node.mAmbient), toGlm(node.mDiffuse),
            toGlm(node.mDirection), static_cast<unsigned>(node.mTexture->getTextureWidth()),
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
        mDirty = true;
    }

    // --------------------------------------------------------------------------------------------------

    InventoryPreview::InventoryPreview(
        Resource::ResourceSystem* resourceSystem, const MWWorld::Ptr& character, int width, int height)
        : CharacterPreview(resourceSystem, character, width, height, osg::Vec3f(0, 700, 71), osg::Vec3f(0, 0, 71))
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
        mAnimation->updatePose(mTime, 0);

        redraw();
    }

    int InventoryPreview::getSlotSelected(int posX, int posY)
    {
        if (!mViewport)
            return -1;
        double projX = (posX / mViewport->width()) * 2 - 1;
        double projY = (posY / mViewport->height()) * 2 - 1;
        const auto hit = pick(projX, projY);
        return hit ? slotForHit(*hit) : -1;
    }

    int CharacterPreview::slotForHit(const SceneHit& hit) const
    {
        return mAnimation ? mAnimation->getSlot(hit.mAttachment) : -1;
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
        const auto& scene = source.sample({ mFrame, 0., mTime, false });
        const auto hit = Render::pick(scene, unproject(-1.), unproject(1.));
        if (!hit)
            return std::nullopt;
        SceneHit result;
        for (auto index : hit->mPath)
        {
            if (scene.mNodes[index].mAttachment)
                result.mAttachment = scene.mNodes[index].mAttachment;
            if (auto* node = source.source(index); node && (result.mPath.empty() || node != result.mPath.back()))
                result.mPath.push_back(node);
        }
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

    RaceSelectionPreview::RaceSelectionPreview(Resource::ResourceSystem* resourceSystem)
        : CharacterPreview(
            resourceSystem, MWMechanics::getPlayer(), 512, 512, osg::Vec3f(0, 125, 8), osg::Vec3f(0, 0, 8))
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
        updateCamera();
        redraw();
    }

    void RaceSelectionPreview::setPrototype(const ESM::NPC& proto)
    {
        mBase = proto;
        mBase.mId = ESM::RefId::stringRefId("Player");
        rebuild();
    }

    void RaceSelectionPreview::updateCamera()
    {
        if (!mAnimation)
            return;
        if (const auto head = mAnimation->getNodeWorldTransform("Bip01 Head"))
        {
            const osg::Vec3f offset = head->getTrans();
            mPreview->setViewMatrix(osg::Matrixf::lookAt(offset + mPosition, offset + mLookAt, osg::Vec3(0, 0, 1)));
        }
        else
            Log(Debug::Error) << "Error: Bip01 Head node not found";
    }

    void RaceSelectionPreview::onSetup()
    {
        mAnimation->play("idle", 1, BlendMask::BlendMask_All, false, 1.0f, "start", "stop", 0.0f, 0);
        mAnimation->runAnimation(0.f);
        mAnimation->updatePose(mTime, 0);
        updateCamera();
    }
}
