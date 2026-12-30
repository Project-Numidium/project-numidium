#include "imagemanager.hpp"

#include <components/debug/debuglog.hpp>
#include <components/files/utils.hpp>
#include <components/misc/pathhelpers.hpp>
#include <components/vfs/manager.hpp>

#include <algorithm>
#include <mutex>

namespace Resource
{
    ImageManager::ImageManager(const VFS::Manager* vfs, double expiryDelay)
        : ResourceManager(vfs, expiryDelay)
    {
        auto image = std::make_shared<Render::Texture>();
        image->mWidth = image->mHeight = 8;
        image->mPixels.resize(8 * 8 * 4, 255);
        for (unsigned i = 1; i < image->mPixels.size(); i += 4)
            image->mPixels[i] = 0;
        mWarningImage = std::move(image);
    }

    ImageManager::~ImageManager() = default;

    void ImageManager::cacheFallback(VFS::Path::NormalizedView path, VFS::Path::NormalizedView fallback)
    {
        if (!mVFS->exists(path) && mVFS->exists(fallback))
            mCache->addEntryToObjectCache(path.value(), getImage(fallback));
    }

    Render::TexturePtr ImageManager::getImage(VFS::Path::NormalizedView path, bool disableFlip)
    {
        std::string key(path.value());
        if (disableFlip)
            key.insert(0, 1, '\0');
        if (auto cached = mCache->getRefFromObjectCache(key))
            return cached;
        Render::TexturePtr result;
        try
        {
            const auto stream = mVFS->get(path);
            const auto size = Files::getStreamSizeLeft(*stream);
            if (size <= 0 || size > (1 << 30))
                throw std::runtime_error("Invalid image file size");
            std::vector<char> bytes(static_cast<std::size_t>(size));
            if (!stream->read(bytes.data(), size))
                throw std::runtime_error("Truncated image file");
            auto image = std::make_shared<Render::Texture>(
                Render::decodeTexture(bytes, Misc::getFileExtension(path.value()), disableFlip));
            image->mName = path.value();
            result = std::move(image);
        }
        catch (const std::exception& error)
        {
            Log(Debug::Error) << "Failed to load texture " << path << ": " << error.what();
            result = mWarningImage;
        }
        mCache->addEntryToObjectCache(key, result);
        return result;
    }

    void ImageManager::setFoliagePatterns(std::vector<std::string> patterns)
    {
        std::unique_lock lock(mPatternMutex);
        mFoliagePatterns = std::move(patterns);
    }

    bool ImageManager::isFoliage(std::string_view texture) const
    {
        std::shared_lock lock(mPatternMutex);
        return std::ranges::any_of(
            mFoliagePatterns, [texture](const auto& token) { return texture.find(token) != std::string_view::npos; });
    }

    Render::TexturePtr ImageManager::materialMap(std::string_view base)
    {
        const auto dot = base.rfind('.');
        if (dot == std::string_view::npos)
            return {};
        const VFS::Path::Normalized path(std::string(base.substr(0, dot)) + "_ormh.dds");
        if (!mVFS->exists(path))
            return {};
        auto image = getImage(path);
        return image == mWarningImage ? nullptr : image;
    }

    void ImageManager::reportStats(unsigned int frameNumber, Misc::FrameStats* stats) const
    {
        Resource::reportStats("Image", frameNumber, mCache->getStats(), *stats);
    }

}
