#ifndef NUMIDIUM_COMPONENTS_RESOURCE_NIFFILEMANAGER_H
#define NUMIDIUM_COMPONENTS_RESOURCE_NIFFILEMANAGER_H

#include <components/nif/niffile.hpp>

#include "resourcemanager.hpp"

namespace Render
{
    struct StaticModel;
}

namespace ToUTF8
{
    class StatelessUtf8Encoder;
}

namespace Resource
{

    /// @brief Handles caching of NIFFiles.
    /// @note May be used from any thread.
    class NifFileManager : public ResourceManager<Nif::NIFFilePtr>
    {
        const ToUTF8::StatelessUtf8Encoder* mEncoder;
        GenericObjectCache<std::string, std::shared_ptr<const Render::StaticModel>> mStaticModels;

    public:
        NifFileManager(const VFS::Manager* vfs, const ToUTF8::StatelessUtf8Encoder* encoder);
        ~NifFileManager();

        /// Retrieve a NIF file from the cache, or load it from the VFS if not cached yet.
        /// @note For performance reasons the NifFileManager does not handle case folding, needs
        /// to be done in advance by other managers accessing the NifFileManager.
        Nif::NIFFilePtr get(VFS::Path::NormalizedView name);

        std::shared_ptr<const Render::StaticModel> getStaticModel(VFS::Path::NormalizedView name);
        void updateCache(double referenceTime) override;
        void clearCache() override;
        void reportStats(unsigned int frameNumber, Misc::FrameStats* stats) const override;
    };

}

#endif
