#ifndef NUMIDIUM_COMPONENTS_ESMLOADER_ACTORBOUNDS_HPP
#define NUMIDIUM_COMPONENTS_ESMLOADER_ACTORBOUNDS_HPP

namespace VFS
{
    class Manager;
}

namespace EsmLoader
{
    struct WorldContent;
    void loadActorBounds(WorldContent& content, const VFS::Manager& vfs);
}

#endif
