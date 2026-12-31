#include "facegenappearance.hpp"
#include "actorappearance.hpp"
#include <components/debug/debuglog.hpp>
#include <components/nif/egm.hpp>
#include <components/nif/materialrules.hpp>
#include <components/resource/imagemanager.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/vfs/manager.hpp>
#include <algorithm>
#include <cstdlib>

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
                StackGuard guard(lua);
                const auto tone = mControls->apply(result.mSymmetric, result.mTextureWeights, sliders, age, gender);
                const auto shape = mControls->mShapeAge.project(result.mSymmetric);
                lua_rawgetfield(lua, -1, "AgeLayers");
                if (lua_isfunction(lua, -1))
                {
                    lua_pushnumber(lua, age.value_or(shape));
                    lua_pushnumber(lua, tone);
                    pushString(lua, result.mAgeSuffix);
                    call(lua, 3, 4);
                    result.mAge = static_cast<float>(checkNumber(lua, -4));
                    result.mDetailLow = checkString(lua, -3);
                    result.mDetailHigh = checkString(lua, -2);
                    result.mDetailBlend = std::clamp(static_cast<float>(checkNumber(lua, -1)), 0.f, 1.f);
                    lua_pop(lua, 4);
                }
                else
                    lua_pop(lua, 1);
            }
            catch (const std::exception& error)
            {
                Log(Debug::Warning) << "Ignoring face controls: " << error.what();
            }
        }
    }

    namespace
    {
        const bool trace = std::getenv("NUMIDIUM_MORPH_PROFILE") != nullptr;

        std::vector<float> coefficients(const Outfit& outfit)
        {
            auto result = outfit.mSymmetric;
            result.insert(result.end(), outfit.mAsymmetric.begin(), outfit.mAsymmetric.end());
            return result;
        }
    }

    void FaceGenAppearance::shape(std::vector<Part>& parts, const Path& path, const Outfit& outfit, std::string_view id)
    {
        if (outfit.mSymmetric.empty() && outfit.mAsymmetric.empty())
            return;
        const auto stem = std::string(path.value()).substr(0, path.value().rfind('.'));
        const Path file(stem + ".egm"), topology(stem + ".tri");
        const auto& vfs = *mResources.getVFS();
        if (!vfs.exists(file))
            return;
        try
        {
            auto& shape = mShapes[path];
            if (!shape.mBasis)
            {
                auto basis = Nif::readEgmBasis(*vfs.get(file), outfit.mSymmetric.size(), outfit.mAsymmetric.size());
                // TRI expression vertices follow the neutral positions. Match once per source NIF.
                size_t index = 0;
                for (; index < parts.size(); ++index)
                {
                    const auto& vertices = parts[index].mMesh->mPositions;
                    if (vertices.size() == basis.mCount
                        || (vfs.exists(topology)
                            && Nif::matchesNeutralMesh(*vfs.get(topology), vertices, basis.mCount)))
                        break;
                }
                if (index == parts.size())
                    throw std::runtime_error("No matching neutral mesh");
                shape.mPart = index;
                shape.mBasis = std::make_shared<Render::ShapeBasis>(std::move(basis));
            }
            auto& part = parts.at(shape.mPart);
            auto edit = std::make_shared<Render::MorphState>();
            edit->mNeutral = part.mMesh;
            edit->mShape = shape.mBasis;
            edit->mWeights = coefficients(outfit);
            edit->mAdjustNormals = path == outfit.mHeadReference || outfit.mStrands.contains(path);
            auto copy = std::make_shared<Render::Mesh>(*part.mMesh);
            Render::applyMorph(copy->mPositions, shape.mBasis->evaluate(edit->mWeights), 1.f);
            if (path == outfit.mMorphModel && vfs.exists(topology))
            {
                auto [it, added] = shape.mDetails.try_emplace(outfit.mMorphName);
                if (added)
                {
                    auto delta = std::make_shared<std::vector<glm::vec3>>(copy->mPositions.size(), glm::vec3(0));
                    if (Nif::applyTriMorph(*vfs.get(topology), outfit.mMorphName, 1.f, *delta))
                        it->second = delta;
                }
                if (it->second)
                {
                    edit->mDetailShape = it->second;
                    edit->mAmount = outfit.mMorphAmount;
                    Render::applyMorph(copy->mPositions, *it->second, edit->mAmount);
                    if (trace)
                        Log(Debug::Verbose) << "Actor detail " << outfit.mMorphName << " " << edit->mAmount;
                }
            }
            if (edit->mAdjustNormals)
                Render::adjustMorphNormals(*copy, part.mMesh->mPositions);
            if (outfit.mEditable)
                part.mEdit = edit;
            part.mMesh = std::move(copy);
            if (trace)
                Log(Debug::Verbose) << "Actor morph " << id << " " << file.value() << " vertices "
                                    << shape.mBasis->mCount;
        }
        catch (const std::exception& error)
        {
            Log(Debug::Warning) << "Skipping " << file.value() << ": " << error.what();
        }
    }

    void FaceGenAppearance::detail(
        Render::MorphState& edit, const Path& texturePath, const Outfit& outfit, Render::TexturePtr normal)
    {
        edit.mNormal = std::move(normal);
        edit.mOverlay = {};
        if (outfit.mDetailLow.empty())
            return;
        const auto& vfs = *mResources.getVFS();
        const auto prefix = std::string(texturePath.value()).substr(0, texturePath.value().rfind('.'));
        const auto layer = [&](const std::string& suffix, bool bump) -> Render::TexturePtr {
            const Path path(prefix + suffix + (bump ? "_n.dds" : ".dds"));
            return vfs.exists(path) ? mResources.getImageManager()->getImage(path) : nullptr;
        };
        const auto blend = [&](bool bump) {
            auto low = layer(outfit.mDetailLow, bump);
            if (outfit.mDetailLow == outfit.mDetailHigh)
                return low;
            return Render::blendDetail(low, layer(outfit.mDetailHigh, bump), outfit.mDetailBlend, bump);
        };
        edit.mOverlay = blend(false);
        if (auto map = blend(true))
            edit.mNormal = std::move(map);
    }

    void FaceGenAppearance::complexion(
        std::vector<Part>& parts, const Path& model, const Path& texturePath, const Outfit& outfit)
    {
        if (parts.empty() || outfit.mTextureWeights.empty() || !parts.front().mSurface.mBase)
            return;
        const auto& vfs = *mResources.getVFS();
        const auto sidecar = Path(std::string(model.value()).substr(0, model.value().rfind('.')) + ".egt");
        if (!vfs.exists(sidecar))
            return;
        try
        {
            auto& basis = mBases[sidecar];
            if (!basis)
                basis = std::make_shared<Nif::TextureBasis>(Nif::TextureBasis::read(*vfs.get(sidecar)));
            Render::MorphState color;
            color.mColor = basis;
            color.mBase = parts.front().mSurface.mBase;
            color.mColorWeights = outfit.mTextureWeights;
            detail(color, texturePath, outfit, parts.front().mSurface.mNormal);
            Render::TexturePtr cached;
            if (const auto it = outfit.mFaceTextures.find(model);
                !outfit.mEditable && it != outfit.mFaceTextures.end() && vfs.exists(it->second))
            {
                try
                {
                    auto candidate = mResources.getImageManager()->getImage(it->second);
                    if (candidate && basis->matches(*candidate, color.mColorWeights))
                        cached = std::move(candidate);
                }
                catch (const std::exception& error)
                {
                    Log(Debug::Warning) << "Ignoring face cache " << it->second.value() << ": " << error.what();
                }
            }
            auto mixed = basis->compose(*color.mBase, color.mColorWeights, color.mOverlay.get(), cached.get());
            for (auto& part : parts)
            {
                part.mSurface.mBase = mixed;
                part.mSurface.mNormal = color.mNormal;
                if (outfit.mEditable)
                {
                    if (!part.mEdit)
                        part.mEdit = std::make_shared<Render::MorphState>();
                    auto& edit = *part.mEdit;
                    edit.mBase = color.mBase;
                    edit.mOverlay = color.mOverlay;
                    edit.mNormal = color.mNormal;
                    edit.mColor = basis;
                    edit.mColorWeights = color.mColorWeights;
                }
            }
            if (trace)
                Log(Debug::Verbose) << "Actor texture " << sidecar.value() << " age=" << outfit.mAge
                                    << " detail=" << bool(color.mOverlay) << " layers=" << outfit.mDetailLow
                                    << "/" << outfit.mDetailHigh << " cache=" << bool(cached);
        }
        catch (const std::exception& error)
        {
            Log(Debug::Warning) << "Ignoring " << sidecar.value() << ": " << error.what();
        }
    }

    void FaceGenAppearance::update(Render::SceneNode& node, const Path& path, const Outfit& prior, const Outfit& outfit)
    {
        if (!node.mEdit)
            return;
        const auto& old = *node.mEdit;
        const bool geometry
            = old.mShape && (prior.mSymmetric != outfit.mSymmetric || prior.mAsymmetric != outfit.mAsymmetric);
        const bool detailShape = old.mDetailShape && prior.mMorphAmount != outfit.mMorphAmount;
        const bool color = old.mColor && old.mColorWeights != outfit.mTextureWeights;
        const bool mapChanged
            = old.mColor && (prior.mDetailLow != outfit.mDetailLow || prior.mDetailHigh != outfit.mDetailHigh
                || prior.mDetailBlend != outfit.mDetailBlend);
        if (!geometry && !detailShape && !color && !mapChanged)
            return;
        auto edit = std::make_shared<Render::MorphState>(old);
        if (geometry)
            edit->mWeights = coefficients(outfit);
        if (detailShape)
            edit->mAmount = outfit.mMorphAmount;
        if (color)
            edit->mColorWeights = outfit.mTextureWeights;
        if (mapChanged)
        {
            const auto& tex = outfit.mTextures.at(path);
            const auto map = Nif::variantNormal(tex);
            detail(*edit, tex, outfit,
                map != tex && mResources.getVFS()->exists(map) ? mResources.getImageManager()->getImage(map) : nullptr);
        }
        node.mEdit = std::move(edit);
    }
}
