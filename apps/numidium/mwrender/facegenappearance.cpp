#include "facegenappearance.hpp"
#include "actorappearance.hpp"
#include <components/debug/debuglog.hpp>
#include <components/nif/egm.hpp>
#include <components/resource/imagemanager.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/vfs/manager.hpp>

namespace MWRender::Replica
{
    FaceGenAppearance::FaceGenAppearance(lua_State* lua, Resource::ResourceSystem& resources)
        : mResources(resources)
    {
        lua_rawgetfield(lua, -1, "FaceControls");
        if (lua_isstring(lua, -1))
        {
            const Path path(LuaUtil::Binding::checkString(lua, -1));
            if (resources.getVFS()->exists(path))
                try
                {
                    mControls = Nif::FaceControls::read(*resources.getVFS()->get(path));
                }
                catch (const std::exception& error)
                {
                    Log(Debug::Warning) << "Ignoring " << path.value() << ": " << error.what();
                }
        }
        lua_pop(lua, 1);
    }

    void FaceGenAppearance::applyControls(
        lua_State* lua, Outfit& result, std::optional<float> age, std::optional<float> gender) const
    {
        using namespace LuaUtil::Binding;
        if (mControls && !result.mTextureWeights.empty() && !result.mSymmetric.empty())
        {
            Nif::FaceControls::Sliders sliders;
            lua_rawgetfield(lua, -1, "Controls");
            if (lua_istable(lua, -1))
            {
                lua_pushnil(lua);
                while (lua_next(lua, -2))
                {
                    sliders.emplace(checkString(lua, -2), static_cast<float>(checkNumber(lua, -1)));
                    lua_pop(lua, 1);
                }
            }
            lua_pop(lua, 1);
            try
            {
                result.mAge = mControls->apply(result.mSymmetric, result.mTextureWeights, sliders, age, gender);
            }
            catch (const std::exception& error)
            {
                Log(Debug::Warning) << "Ignoring face controls: " << error.what();
            }
        }
    }

    void FaceGenAppearance::shape(std::vector<Part>& parts, const Path& path, const Outfit& outfit, std::string_view id)
    {
        const auto& symmetric = outfit.mSymmetric;
        const auto& asymmetric = outfit.mAsymmetric;
        if (symmetric.empty() && asymmetric.empty())
            return;
        auto name = std::string(path.value());
        if (const auto dot = name.rfind('.'); dot != std::string::npos)
            name.resize(dot);
        const Path file(name + ".egm");
        if (!mResources.getVFS()->exists(file))
            return;
        try
        {
            auto input = mResources.getVFS()->get(file);
            std::string tri(file.value());
            const auto extension = tri.rfind('.');
            if (extension != std::string::npos)
                tri.replace(extension, std::string::npos, ".tri");
            const Path topology(tri);
            auto metadata = mResources.getVFS()->exists(topology) ? mResources.getVFS()->get(topology) : nullptr;
            const auto offsets = Nif::readEgm(*input, symmetric, asymmetric);
            for (auto& part : parts)
            {
                const auto& positions = part.mMesh->mPositions;
                if (positions.size() != offsets.size()
                    && (!metadata || !Nif::matchesNeutralMesh(*metadata, positions, offsets.size())))
                    continue;
                // Only the actor with this face owns the new neutral mesh.
                auto copy = std::make_shared<Render::Mesh>(*part.mMesh);
                Render::applyMorph(copy->mPositions, offsets, 1.f);
                if (path == outfit.mMorphModel && metadata)
                {
                    metadata->clear();
                    metadata->seekg(0);
                    if (Nif::applyTriMorph(*metadata, outfit.mMorphName, outfit.mMorphAmount, copy->mPositions))
                        Log(Debug::Verbose) << "Actor detail " << outfit.mMorphName << " " << outfit.mMorphAmount;
                }
                if (outfit.mStrands.contains(path))
                    Render::adjustMorphNormals(*copy, positions);
                part.mMesh = std::move(copy);
                Log(Debug::Verbose) << "Actor morph " << id << " " << file.value() << " vertices " << offsets.size();
                return;
            }
            Log(Debug::Warning) << "No matching mesh for " << file.value();
        }
        catch (const std::exception& error)
        {
            Log(Debug::Warning) << "Skipping " << file.value() << ": " << error.what();
        }
    }

    void FaceGenAppearance::complexion(
        std::vector<Part>& parts, const Path& model, const Path& texturePath, const Outfit& outfit)
    {
        if (parts.empty() || outfit.mTextureWeights.empty())
            return;
        const auto& vfs = *mResources.getVFS();
        const auto sidecar = Path(std::string(model.value()).substr(0, model.value().rfind('.')) + ".egt");
        if (!vfs.exists(sidecar))
            return;
        try
        {
            auto it = mBases.find(sidecar);
            if (it == mBases.end())
                it = mBases.emplace(sidecar, Nif::TextureBasis::read(*vfs.get(sidecar))).first;
            auto* images = mResources.getImageManager();
            Render::TexturePtr detail, normal;
            if (!outfit.mAgeSuffix.empty() && std::isfinite(outfit.mAge) && outfit.mAge > 0)
            {
                const int decade = static_cast<int>(std::round(std::clamp(outfit.mAge, 10.f, 60.f) / 10)) * 10;
                const auto prefix = std::string(texturePath.value()).substr(0, texturePath.value().rfind('.'))
                    + outfit.mAgeSuffix + std::to_string(decade);
                const Path diffuse(prefix + ".dds"), map(prefix + "_n.dds");
                if (vfs.exists(diffuse))
                    detail = images->getImage(diffuse);
                if (vfs.exists(map))
                    normal = images->getImage(map);
            }
            auto mixed = it->second.compose(*parts.front().mSurface.mBase, outfit.mTextureWeights, detail.get());
            for (auto& part : parts)
            {
                part.mSurface.mBase = mixed;
                if (normal)
                    part.mSurface.mNormal = normal;
            }
            Log(Debug::Verbose) << "Actor texture " << sidecar.value() << " age=" << outfit.mAge
                                << " detail=" << bool(detail);
        }
        catch (const std::exception& error)
        {
            Log(Debug::Warning) << "Ignoring " << sidecar.value() << ": " << error.what();
        }
    }
}
