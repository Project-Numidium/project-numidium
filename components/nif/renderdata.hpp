#ifndef NUMIDIUM_COMPONENTS_NIF_RENDERDATA_HPP
#define NUMIDIUM_COMPONENTS_NIF_RENDERDATA_HPP

#include <components/render/scene.hpp>

#include <memory>
#include <optional>

namespace Render
{
    struct Hierarchy;
    struct StaticModel;
    struct Skin;
}
namespace Nif
{
    struct NIFFile;
    // Node IDs are the original record indices plus one. Mesh streams remain in the parsed file.
    Render::Hierarchy describeHierarchy(const NIFFile& file);
    // Returns null when a placement requires simulation controllers or non-triangle primitives.
    std::shared_ptr<const Render::StaticModel> staticModel(const NIFFile& file);
    struct NiSkinInstance;
    Render::Skin describeSkin(const NiSkinInstance& skin, size_t vertices);
    struct NiGeometry;
    struct NiMaterialProperty;
    struct NiTexturingProperty;
    struct NiSourceTexture;

    // Views borrow the parsed file. Neither parsing nor collision extraction needs a graphics context.
    Render::MeshView describeMesh(const NiGeometry& geometry);
    Render::Material describeMaterial(const NiMaterialProperty& property);
    Render::TextureSource describeSource(const NiSourceTexture& texture);
    std::optional<Render::TextureView> describeTexture(const NiTexturingProperty& property, std::size_t stage);
}

#endif
