#ifndef NUMIDIUM_COMPONENTS_RESOURCE_COLLADACOLLISION_HPP
#define NUMIDIUM_COMPONENTS_RESOURCE_COLLADACOLLISION_HPP

#include <components/vfs/pathutil.hpp>

#include <iosfwd>
#include <memory>

namespace Resource
{
    struct CollisionShape;
    std::shared_ptr<const CollisionShape> loadColladaCollision(VFS::Path::NormalizedView path, std::istream& stream);
}

#endif
