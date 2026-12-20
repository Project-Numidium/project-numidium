#include "bulletshapemanager.hpp"
#include <memory>

#include <cstring>

#include <components/misc/pathhelpers.hpp>
#include <components/vfs/manager.hpp>
#include <components/vfs/pathutil.hpp>

#include <components/nifbullet/bulletnifloader.hpp>

#include "bulletshape.hpp"
#include "multiobjectcache.hpp"
#include "niffilemanager.hpp"
#include "objectcache.hpp"
#include "scenemanager.hpp"

namespace Resource
{

    BulletShapeManager::BulletShapeManager(
        const VFS::Manager* vfs, SceneManager* sceneMgr, NifFileManager* nifFileManager, double expiryDelay)
        : ResourceManager(vfs, expiryDelay)
        , mInstanceCache(std::make_unique<MultiObjectCache<std::shared_ptr<BulletShapeInstance>>>())
        , mSceneManager(sceneMgr)
        , mGeometry(vfs, *nifFileManager, expiryDelay)
    {
    }

    BulletShapeManager::~BulletShapeManager() = default;

    std::shared_ptr<const BulletShape> BulletShapeManager::getShape(VFS::Path::NormalizedView name)
    {
        if (std::shared_ptr<const BulletShape> cached = mCache->getRefFromObjectCache(name))
            return cached;

        std::shared_ptr<BulletShape> shape;

        const std::string_view ext = Misc::getFileExtension(name.value());
        if (ext == "nif")
        {
            shape = NifBullet::buildShape(mGeometry.getShape(name));
        }
        else if (ext == "spt")
        {
            // SpeedTree models are drawn as billboards, which have no collision
            return shape;
        }
        else
        {
            osg::ref_ptr<const osg::Node> node(mSceneManager->getTemplate(name));
            // OSG has no const visitor interface. The collision importer only reads the node.
            shape = NifBullet::buildShape(loadSceneCollision(*const_cast<osg::Node*>(node.get()), name));
            if (!shape)
                return {};
        }

        mCache->addEntryToObjectCache(name.value(), shape);

        return shape;
    }

    std::shared_ptr<BulletShapeInstance> BulletShapeManager::cacheInstance(VFS::Path::NormalizedView name)
    {
        std::shared_ptr<BulletShapeInstance> instance = createInstance(name);
        if (instance != nullptr)
            mInstanceCache->addEntryToObjectCache(name, instance);
        return instance;
    }

    std::shared_ptr<BulletShapeInstance> BulletShapeManager::getInstance(VFS::Path::NormalizedView name)
    {
        if (std::shared_ptr<BulletShapeInstance> cached = mInstanceCache->takeFromObjectCache(name))
            return cached;
        return createInstance(name);
    }

    std::shared_ptr<BulletShapeInstance> BulletShapeManager::createInstance(VFS::Path::NormalizedView name)
    {
        if (std::shared_ptr<const BulletShape> shape = getShape(name))
            return makeInstance(std::move(shape));
        return std::shared_ptr<BulletShapeInstance>();
    }

    void BulletShapeManager::updateCache(double referenceTime)
    {
        ResourceManager<std::shared_ptr<const BulletShape>>::updateCache(referenceTime);

        mInstanceCache->removeUnreferencedObjectsInCache();
        mGeometry.setExpiryDelay(getExpiryDelay());
        mGeometry.updateCache(referenceTime);
    }

    void BulletShapeManager::clearCache()
    {
        ResourceManager<std::shared_ptr<const BulletShape>>::clearCache();

        mInstanceCache->clear();
        mGeometry.clearCache();
    }

    void BulletShapeManager::reportStats(unsigned int frameNumber, osg::Stats* stats) const
    {
        mGeometry.reportStats(frameNumber, stats);
        Resource::reportStats("Shape", frameNumber, mCache->getStats(), *stats);
        Resource::reportStats("Shape Instance", frameNumber, mInstanceCache->getStats(), *stats);
    }

}
