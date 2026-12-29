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
        std::vector<Channel> mTracks;
        std::vector<size_t> mSwitches;
        bool hasSwitch(std::string_view name) const;
        bool select(std::string_view name, unsigned child);
        bool mBillboard = false;
        bool mDynamicBounds = false;
        std::shared_ptr<SceneModel> instantiate() const;
        void updateBounds();
    };

    VFS::Path::Normalized colladaTexture(
        std::string_view source, VFS::Path::NormalizedView model, const VFS::Manager& vfs);
    std::shared_ptr<const SceneModel> buildSceneModel(
        const Model& model, VFS::Path::NormalizedView path, ImageManager& images);
}

#endif
