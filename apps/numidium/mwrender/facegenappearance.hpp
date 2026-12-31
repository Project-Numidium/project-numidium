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
        struct Shape
        {
            std::shared_ptr<const Render::ShapeBasis> mBasis;
            size_t mPart = 0;
            std::map<std::string, std::shared_ptr<const std::vector<glm::vec3>>> mDetails;
        };
        std::map<Path, Shape> mShapes;
        std::map<Path, std::shared_ptr<const Nif::TextureBasis>> mBases;
        void detail(Render::MorphState& edit, const Path& texture, const Outfit& outfit, Render::TexturePtr normal);

    public:
        FaceGenAppearance(lua_State* lua, Resource::ResourceSystem& resources);
        void applyControls(lua_State* lua, Outfit& result, std::optional<float> age, std::optional<float> gender) const;
        void update(Render::SceneNode& node, const Path& model, const Outfit& prior, const Outfit& outfit);
        void shape(std::vector<Part>& parts, const Path& path, const Outfit& outfit, std::string_view id);
        void complexion(std::vector<Part>& parts, const Path& model, const Path& texturePath, const Outfit& outfit);
    };
}

#endif
