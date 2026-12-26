#ifndef NUMIDIUM_MWRENDER_TEXTUREREPORT_H
#define NUMIDIUM_MWRENDER_TEXTUREREPORT_H

#include <iosfwd>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <components/vfs/pathutil.hpp>

namespace MWWorld
{
    class Ptr;
}

namespace MWRender
{
    struct ModelTextures
    {
        std::string_view mPart;
        VFS::Path::Normalized mModel;
        std::vector<std::pair<std::string, std::string>> mTextures;
        bool mFromTemplate = false;
    };

    std::vector<ModelTextures> getModelTextures(const MWWorld::Ptr& ptr, const VFS::Path::Normalized& model);

    // Lists the textures bound to the object's scene graph, falling back to its model's template, then each NPC body
    // part with its model and textures. Output for the BetaComment console command.
    void reportTextures(std::ostream& msg, const MWWorld::Ptr& ptr, const VFS::Path::Normalized& model);
}

#endif
