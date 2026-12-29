#include "niffilemanager.hpp"

#include <iostream>

#include <components/nif/renderdata.hpp>
#include <components/vfs/manager.hpp>

#include "objectcache.hpp"

namespace Resource
{

    NifFileManager::NifFileManager(const VFS::Manager* vfs, const ToUTF8::StatelessUtf8Encoder* encoder)
        // NIF files aren't needed any more once the converted objects are cached in SceneManager / CollisionShapeManager,
        // so no point in using an expiry delay.
        : ResourceManager(vfs, 0)
        , mEncoder(encoder)
    {
    }

    NifFileManager::~NifFileManager() = default;

    Nif::NIFFilePtr NifFileManager::get(VFS::Path::NormalizedView name)
    {
        if (Nif::NIFFilePtr cached = mCache->getRefFromObjectCache(name))
            return cached;

        auto file = std::make_shared<Nif::NIFFile>(name);
        Nif::Reader reader(*file, mEncoder);
        reader.parse(mVFS->get(name));
        mCache->addEntryToObjectCache(name.value(), file);
        return file;
    }

    std::shared_ptr<const Render::StaticModel> NifFileManager::getStaticModel(VFS::Path::NormalizedView name)
    {
        if (auto model = mStaticModels.getRefFromObjectCache(name))
            return model;
        auto model = Nif::staticModel(*get(name));
        if (model)
            mStaticModels.addEntryToObjectCache(name.value(), model);
        return model;
    }

    void NifFileManager::updateCache(double referenceTime)
    {
        ResourceManager::updateCache(referenceTime);
        mStaticModels.update(referenceTime, mExpiryDelay);
    }

    void NifFileManager::clearCache()
    {
        ResourceManager::clearCache();
        mStaticModels.clear();
    }

    void NifFileManager::reportStats(unsigned int frameNumber, Misc::FrameStats* stats) const
    {
        Resource::reportStats("Nif", frameNumber, mCache->getStats(), *stats);
    }

}
