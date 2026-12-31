#ifndef NUMIDIUM_MWRENDER_FACEGENAPPEARANCE_HPP
#define NUMIDIUM_MWRENDER_FACEGENAPPEARANCE_HPP

#include "actorrig.hpp"
#include <components/nif/facegen.hpp>
#include <components/render/hierarchy.hpp>

namespace MWRender::Replica
{
    struct Part;
    struct Outfit;
    class FaceGenAppearance
    {
        Resource::ResourceSystem& mResources;
        std::optional<Nif::FaceControls> mControls;
        std::map<Path, Nif::TextureBasis> mBases;

    public:
        FaceGenAppearance(lua_State* lua, Resource::ResourceSystem& resources);
        void applyControls(lua_State* lua, Outfit& result, std::optional<float> age, std::optional<float> gender) const;
        void shape(std::vector<Part>& parts, const Path& path, const Outfit& outfit, std::string_view id);
        void complexion(std::vector<Part>& parts, const Path& model, const Path& texturePath, const Outfit& outfit);
    };
}

#endif
