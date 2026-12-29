#ifndef NUMIDIUM_COMPONENTS_RESOURCE_SCENEMODEL_HPP
#define NUMIDIUM_COMPONENTS_RESOURCE_SCENEMODEL_HPP

#include "animation.hpp"
#include "model.hpp"

#include <components/render/hierarchy.hpp>

namespace Resource
{
    class ImageManager;

    // An immutable, renderer-independent template. Controllers reference slots in the model, never scene objects.
    struct SceneModel : Render::StaticModel
    {
        struct Channel
        {
            size_t mIndex;
            AnimationTrack mTrack;
            bool mAutoPlay;
        };
        struct Morph
        {
            size_t mIndex;
            Nif::ControllerTime mClock;
            bool mAutoPlay;
            std::vector<Nif::FloatInterpolator> mKeys;
            std::vector<float> mFactors;
            std::vector<float> mWeights;
            void sample(Render::SceneNode& node, float time);
        };
        struct Controller
        {
            size_t mIndex;
            Nif::ControllerTime mClock;
            bool mAutoPlay;
            // Each copy owns its interpolation cursor and simulation state.
            std::function<void(Render::SceneNode&, float, double, const glm::dmat4&)> mSample;
            size_t mTarget = Render::NoParent;
        };
        std::vector<std::function<void(SceneModel&, double)>> mUpdates;
        std::vector<Controller> mControllers;
        std::vector<Channel> mTracks;
        bool animated() const
        {
            return !mUpdates.empty() || !mControllers.empty() || !mTracks.empty() || !mMorphs.empty();
        }
        std::vector<Morph> mMorphs;
        SceneUtil::TextKeyMap mTextKeys;
        float mDuration = 0.f;
        std::vector<size_t> mEffectTextures;
        std::map<size_t, std::vector<std::string>> mMetadata;
        void configureEffect(Render::TexturePtr texture, bool firstOnly, bool ambient);
        bool mSkinned = false;
        bool mHasGeometry = false;
        bool mCollada = false;
        bool requiresRig() const { return mSkinned || !mMorphs.empty() || !mHasGeometry; }
        std::vector<size_t> mSwitches;
        std::vector<size_t> mCustomBones;
        bool appendBones(const SceneModel& source);
        bool hasNode(std::string_view name) const;
        bool hasSwitch(std::string_view name) const;
        bool select(std::string_view name, unsigned child);
        bool mBillboard = false;
        bool mDynamicBounds = false;
        std::shared_ptr<SceneModel> instantiate(
            std::optional<std::string_view> filter = {}, bool skeletonOnly = false) const;
        void updateBounds();
    };

    VFS::Path::Normalized colladaTexture(
        std::string_view source, VFS::Path::NormalizedView model, const VFS::Manager& vfs);
    std::shared_ptr<const SceneModel> buildSceneModel(
        const Model& model, VFS::Path::NormalizedView path, ImageManager& images);
}

#endif
