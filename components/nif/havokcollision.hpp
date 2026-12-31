#ifndef NUMIDIUM_COMPONENTS_NIF_HAVOKCOLLISION_HPP
#define NUMIDIUM_COMPONENTS_NIF_HAVOKCOLLISION_HPP

namespace Resource
{
    struct CollisionShape;
}

namespace Nif
{
    struct NiAVObject;
    struct Parent;

    void appendHavokTrigger(const NiAVObject& node, Resource::CollisionShape& result);
    void appendHavokCollision(const NiAVObject& node, const Parent* parent, Resource::CollisionShape& result);
}

#endif
