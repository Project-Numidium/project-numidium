#ifndef NUMIDIUM_COMPONENTS_NIFBULLET_BULLETNIFLOADER_HPP
#define NUMIDIUM_COMPONENTS_NIFBULLET_BULLETNIFLOADER_HPP

#include <components/nif/niffile.hpp>
#include <components/resource/bulletshape.hpp>

namespace NifBullet
{
    std::shared_ptr<Resource::BulletShape> buildShape(std::shared_ptr<const Resource::CollisionShape> source);

    // Compatibility adapter while native tools and diagnostics still use Bullet shapes.
    class BulletNifLoader
    {
    public:
        std::shared_ptr<Resource::BulletShape> load(Nif::FileView file);
        std::shared_ptr<Resource::BulletShape> loadInteractionMesh(Nif::FileView file);
        std::shared_ptr<Resource::BulletShape> loadVisualMesh(Nif::FileView file);
    };
}
#endif
