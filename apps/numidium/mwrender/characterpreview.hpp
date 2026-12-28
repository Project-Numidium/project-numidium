#ifndef MWRENDER_CHARACTERPREVIEW_H
#define MWRENDER_CHARACTERPREVIEW_H

#include <memory>
#include <optional>
#include <osg/ref_ptr>

#include <osg/PositionAttitudeTransform>

#include <components/esm3/loadnpc.hpp>

#include <components/resource/resourcesystem.hpp>

#include "../mwworld/ptr.hpp"

namespace osg
{
    class Texture2D;
    class Camera;
    class Group;
    class Viewport;
    class StateSet;
}

namespace MyGUI
{
    class ITexture;
}

namespace MWRender
{

    class NpcAnimation;
    class DrawOnceCallback;
    class CharacterPreviewRTTNode;

    struct ViewSettings
    {
        osg::Vec3f mPosition{ 0, 100, 0 };
        osg::Vec3f mTarget{ 0, 0, 0 };
        osg::Vec3f mUp{ 0, 0, 1 };
        osg::Vec4f mBackground{ 0, 0, 0, 0 };
        osg::Vec4f mAmbient{ 0.5f, 0.5f, 0.5f, 1 };
        osg::Vec4f mDiffuse{ 0.8f, 0.8f, 0.8f, 1 };
        osg::Vec3f mDirection{ 0, 1, 1 };
        float mFov = 45;
        float mNear = 1;
        float mFar = 10000;
        float mOrthoHeight = 150;
        bool mOrthographic = false;
    };

    struct PreviewView
    {
        osg::Group* mRoot;
        osg::Matrixf mView;
        osg::Matrixf mProjection;
        osg::Vec4f mClear;
        osg::Vec4f mAmbient;
        osg::Vec4f mDiffuse;
        osg::Vec4f mDirection;
        unsigned mWidth, mHeight;
    };

    std::optional<PreviewView> describePreview(osg::Texture2D& texture);

    struct SceneHit
    {
        osg::NodePath mPath;
        osg::Vec3f mPosition;
        osg::Vec3f mNormal;
    };

    class PreviewScene
    {
    public:
        PreviewScene(osg::Group* parent, Resource::ResourceSystem* resourceSystem, int width, int height);
        virtual ~PreviewScene();
        PreviewScene(const PreviewScene&) = delete;
        PreviewScene& operator=(const PreviewScene&) = delete;

        int getTextureWidth() const;
        int getTextureHeight() const;
        std::unique_ptr<MyGUI::ITexture> makeGuiTexture();
        void redraw();
        void configure(const ViewSettings& settings, double time);
        void updateIfDirty(osg::FrameStamp* stamp);
        osg::Group& root();
        static void prepareModel(osg::Node& node);
        std::optional<SceneHit> pick(double x, double y);

    protected:
        osg::ref_ptr<osg::Group> mParent;
        Resource::ResourceSystem* mResourceSystem;
        osg::ref_ptr<osg::StateSet> mTextureStateSet;
        osg::ref_ptr<DrawOnceCallback> mDrawOnceCallback;
        osg::ref_ptr<CharacterPreviewRTTNode> mRTTNode;
        int mSizeX;
        int mSizeY;
    };

    class CharacterPreview : public PreviewScene
    {
    public:
        CharacterPreview(osg::Group* parent, Resource::ResourceSystem* resourceSystem, const MWWorld::Ptr& character,
            int sizeX, int sizeY, const osg::Vec3f& position, const osg::Vec3f& lookAt);
        ~CharacterPreview() override;
        void rebuild();
        void attachTo(osg::Group& parent);
        int slotForPath(const osg::NodePath& path) const;

    protected:
        virtual bool renderHeadOnly() { return false; }
        void setBlendMode();
        virtual void onSetup();

        osg::Vec3f mPosition;
        osg::Vec3f mLookAt;

        MWWorld::Ptr mCharacter;

        std::unique_ptr<MWRender::NpcAnimation> mAnimation;
        osg::ref_ptr<osg::PositionAttitudeTransform> mNode;
        std::string mCurrentAnimGroup;
    };

    class InventoryPreview : public CharacterPreview
    {
    public:
        InventoryPreview(osg::Group* parent, Resource::ResourceSystem* resourceSystem, const MWWorld::Ptr& character,
            int width = 512, int height = 1024);

        void updatePtr(const MWWorld::Ptr& ptr);

        void update(unsigned hiddenSlots = 0); // Render preview again, e.g. after changed equipment
        void setViewport(int sizeX, int sizeY);

        int getSlotSelected(int posX, int posY);

    protected:
        osg::ref_ptr<osg::Viewport> mViewport;

        void onSetup() override;
    };

    class UpdateCameraCallback;

    class RaceSelectionPreview : public CharacterPreview
    {
        ESM::NPC mBase;
        MWWorld::LiveCellRef<ESM::NPC> mRef;

    protected:
        bool renderHeadOnly() override { return true; }
        void onSetup() override;

    public:
        RaceSelectionPreview(osg::Group* parent, Resource::ResourceSystem* resourceSystem);
        virtual ~RaceSelectionPreview();

        void setAngle(float angleRadians);

        const ESM::NPC& getPrototype() const { return mBase; }

        void setPrototype(const ESM::NPC& proto);

    private:
        osg::ref_ptr<UpdateCameraCallback> mUpdateCameraCallback;

        float mPitchRadians;
    };

}

#endif
