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
        std::vector<Channel> mTracks;
        std::vector<Morph> mMorphs;
        SceneUtil::TextKeyMap mTextKeys;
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
