#include "staticinterior.hpp"

#include "cellindex.hpp"

#include <components/esm3/loadligh.hpp>
#include <components/luav2/morrowindrecords.hpp>
#include <components/luav2/recordcatalog.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/sceneutil/lightcommon.hpp>

#include <cmath>
#include <numbers>
#include <stdexcept>

namespace EsmLoader
{
    StaticInterior describeStaticInterior(const WorldContent& world, float viewDistance)
    {
        if (world.mTes4)
            return { describeInterior(world, *world.mRecords), world.mPlacements };

        const auto key = cellKey(world.mCellName);
        if (world.mLand || !world.mIndex || !world.mIndex->mCells.contains(key))
            throw std::invalid_argument("Expected an interior cell: " + world.mCellName);

        const auto color = [](std::uint32_t rgb) -> Render::Color {
            return { (rgb & 255) / 255.f, ((rgb >> 8) & 255) / 255.f, ((rgb >> 16) & 255) / 255.f, 1.f };
        };
        const auto& ambient = world.mIndex->mCells.at(key).mAmbi;
        // Match the legacy indoor light vector (-1, pi/4, pi/4).
        constexpr float axis = std::numbers::pi_v<float> / 4;
        constexpr float degrees = 180 / std::numbers::pi_v<float>;
        const float azimuth = std::atan2(-1.f, axis) * degrees;
        const float elevation = std::atan2(axis, std::hypot(1.f, axis)) * degrees;
        const float fogEnd = ambient.mFogDensity == 0 ? 0 : viewDistance;
        StaticInterior result{ { color(ambient.mAmbient), color(ambient.mSunlight), color(ambient.mFog),
                                   fogEnd * (1 - ambient.mFogDensity), fogEnd, azimuth, elevation, {} },
            {} };
        for (const auto& [id, ref] : readReferences(*world.mIndex, key))
        {
            if (ref.mCount <= 0 || Misc::ResourceHelpers::isHiddenMarker(ref.mRefID))
                continue;
            const auto* base = world.mRecords->find(ref.mRefID.serializeText());
            if (!base)
                continue;
            using namespace LuaV2::MorrowindRecords;
            if (base->mType == &Light)
            {
                ESM::Light light{};
                const auto& fields = base->mFields;
                light.mData.mRadius = static_cast<int>(std::get<double>(fields.at("Radius")));
                light.mData.mColor = static_cast<std::uint32_t>(std::get<double>(fields.at("Color")));
                light.mData.mFlags = static_cast<int>(std::get<double>(fields.at("Flags")));
                result.mLighting.mLights.push_back({ id.toUint32(), ref.mPos, SceneUtil::LightCommon(light),
                    base->mModel, ref.mRefID.serializeText(), ref.mScale });
            }
            if (!base->mModel.empty() && base->mType != &NPC && base->mType != &Creature)
                result.mModels.push_back({ id.toUint32(), VFS::Path::Normalized(base->mModel), ref.mPos, ref.mScale });
        }
        return result;
    }
}
