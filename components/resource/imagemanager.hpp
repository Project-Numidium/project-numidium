#ifndef NUMIDIUM_COMPONENTS_RESOURCE_IMAGEMANAGER_H
#define NUMIDIUM_COMPONENTS_RESOURCE_IMAGEMANAGER_H

#include <components/render/texture.hpp>
#include <components/vfs/pathutil.hpp>

#include <shared_mutex>
#include <string>
#include <string_view>
#include <vector>

#include "resourcemanager.hpp"

namespace Resource
{

    /// @brief Handles loading/caching of Images.
    /// @note May be used from any thread.
    class ImageManager : public ResourceManager<Render::TexturePtr>
    {
    public:
        explicit ImageManager(const VFS::Manager* vfs, double expiryDelay);
        ~ImageManager();

        /// Create or retrieve an Image
        /// Returns the dummy image if the given image is not found.
        Render::TexturePtr getImage(VFS::Path::NormalizedView path, bool disableFlip = false);

        // Rules apply when a world material is built, including background cell builds.
        void setFoliagePatterns(std::vector<std::string> patterns);
        bool isFoliage(std::string_view texture) const;

        // Optional linear occlusion, roughness, metalness and height companion.
        Render::TexturePtr materialMap(std::string_view base);

        Render::TexturePtr getWarningImage() const { return mWarningImage; }

        /// Populate a missing texture slot without shadowing installed overrides.
        void cacheFallback(VFS::Path::NormalizedView path, VFS::Path::NormalizedView fallback);

        void reportStats(unsigned int frameNumber, Misc::FrameStats* stats) const override;

    private:
        mutable std::shared_mutex mPatternMutex;
        std::vector<std::string> mFoliagePatterns;
        Render::TexturePtr mWarningImage;

        ImageManager(const ImageManager&);
        void operator=(const ImageManager&);
    };

}

#endif
