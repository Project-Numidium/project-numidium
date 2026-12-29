#ifndef MWRENDER_CHARACTERPREVIEW_H
#define MWRENDER_CHARACTERPREVIEW_H

#include <components/misc/vector.hpp>
#include <components/render/uitexture.hpp>
#include <memory>
#include <optional>

#include <components/sceneutil/placement.hpp>

#include <components/esm3/loadnpc.hpp>
#include <components/render/rig.hpp>
#include <components/render/scenesource.hpp>
#include <glm/mat4x4.hpp>

#include <components/resource/resourcesystem.hpp>

#include "../mwworld/ptr.hpp"


namespace MyGUI
{
    class ITexture;
}

namespace MWRender
{

    class NpcAnimation;
    class PreviewNode;

    struct ViewSettings
    {
        Misc::Vec3f mPosition{ 0, 100, 0 };
        Misc::Vec3f mTarget{ 0, 0, 0 };
        Misc::Vec3f mUp{ 0, 0, 1 };
        Misc::Vec4f mBackground{ 0, 0, 0, 0 };
        Misc::Vec4f mAmbient{ 0.5f, 0.5f, 0.5f, 1 };
        Misc::Vec4f mDiffuse{ 0.8f, 0.8f, 0.8f, 1 };
        Misc::Vec3f mDirection{ 0, 1, 1 };
        float mFov = 45;
        float mNear = 1;
        float mFar = 10000;
        float mOrthoHeight = 150;
        bool mOrthographic = false;
    };

    struct PreviewView
    {
        std::shared_ptr<Render::SceneSource> mSource;
        glm::mat4 mView, mProjection;
        glm::vec4 mClear, mAmbient, mDiffuse, mDirection;
        unsigned mWidth, mHeight;
    };

    std::optional<PreviewView> describePreview(const Render::UiTexture& texture);

    struct SceneHit
    {
        Render::SceneIndex mAttachment;
        std::vector<const SceneUtil::Placement*> mPath;
        Misc::Vec3f mPosition;
        Misc::Vec3f mNormal;
    };

    class PreviewScene
    {
    public:
        PreviewScene(Resource::ResourceSystem* resourceSystem, int width, int height);
        virtual ~PreviewScene();
        PreviewScene(const PreviewScene&) = delete;
        PreviewScene& operator=(const PreviewScene&) = delete;

        int getTextureWidth() const;
        int getTextureHeight() const;
        std::unique_ptr<MyGUI::ITexture> makeGuiTexture();
        void redraw();
        void configure(const ViewSettings& settings, double time);
        void updateIfDirty(Render::FrameTime frameTime);
        SceneUtil::Placement& root();
        std::optional<SceneHit> pick(double x, double y);

    protected:
        Resource::ResourceSystem* mResourceSystem;
        double mTime = 0.;
        unsigned mFrame = 0;
        bool mDirty = true;
        std::shared_ptr<PreviewNode> mPreview;
        int mSizeX;
        int mSizeY;
    };

    class CharacterPreview : public PreviewScene
    {
    public:
        CharacterPreview(Resource::ResourceSystem* resourceSystem, const MWWorld::Ptr& character, int sizeX, int sizeY,
            const Misc::Vec3f& position, const Misc::Vec3f& lookAt);
        ~CharacterPreview() override;
        void rebuild();
        void attachTo(const SceneUtil::PlacementPtr& parent);
        int slotForHit(const SceneHit& hit) const;

    protected:
        virtual bool renderHeadOnly() { return false; }
        virtual void onSetup() {}

        Misc::Vec3f mPosition;
        Misc::Vec3f mLookAt;

        MWWorld::Ptr mCharacter;

        std::unique_ptr<MWRender::NpcAnimation> mAnimation;
        SceneUtil::PlacementPtr mNode;
        std::weak_ptr<SceneUtil::Placement> mParent;
        std::string mCurrentAnimGroup;
    };

    class InventoryPreview : public CharacterPreview
    {
    public:
        InventoryPreview(Resource::ResourceSystem* resourceSystem, const MWWorld::Ptr& character, int width = 512,
            int height = 1024);

        void updatePtr(const MWWorld::Ptr& ptr);

        void update(unsigned hiddenSlots = 0); // Render preview again, e.g. after changed equipment
        void setViewport(int sizeX, int sizeY);

        int getSlotSelected(int posX, int posY);

    protected:
        int mViewportWidth = 0;
        int mViewportHeight = 0;

        void onSetup() override;
    };

    class RaceSelectionPreview : public CharacterPreview
    {
        ESM::NPC mBase;
        MWWorld::LiveCellRef<ESM::NPC> mRef;

    protected:
        bool renderHeadOnly() override { return true; }
        void onSetup() override;

    public:
        RaceSelectionPreview(Resource::ResourceSystem* resourceSystem);
        virtual ~RaceSelectionPreview();

        void setAngle(float angleRadians);

        const ESM::NPC& getPrototype() const { return mBase; }

        void setPrototype(const ESM::NPC& proto);

    private:
        void updateCamera();

        float mPitchRadians;
    };

}

#endif
