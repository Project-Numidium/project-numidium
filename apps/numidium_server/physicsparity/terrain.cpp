#include <components/esm3/loadland.hpp>
#include <components/esmloader/worldcontent.hpp>
#include <components/network/content.hpp>
#include <components/network/worldsession.hpp>
#include <components/physics/worldqueries.hpp>
#include <components/physics/scene.hpp>
#include <components/resource/collisionshape.hpp>

#include <filesystem>
#include <fstream>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace
{
    constexpr int side = ESM::Land::LAND_SIZE;
    constexpr int size = ESM::Land::REAL_SIZE;
    constexpr int step = size / (side - 1);

}

// Compare each surface with its own captured fractions before comparing the two surfaces.
void verifyTerrainParity(const char* config)
{
    std::vector<float> heights(side * side, 0.f);
    heights[31 + 31 * side] = 64.f;
    Physics::Geometry geometry;
    if (config)
    {
        const auto world = Network::Content::loadWorld(Network::Content::readConfig(config));
        const auto& cell = world.worldContent();
        if (!cell || !cell->mLand)
            throw std::invalid_argument("Terrain comparison requires an exterior cell with LAND");
        heights.assign(cell->mLand->mHeights.begin(), cell->mLand->mHeights.end());
        for (const auto& body : cell->mGeometry)
            if (body.mLayer == Physics::Layer::Terrain)
                geometry.push_back(body);
        if (geometry.size() != 1)
            throw std::runtime_error("Expected a single terrain body");
    }
    else
    {
        auto ground = std::make_shared<Resource::CollisionShape>();
        ground->mRoot = Resource::Heightfield{ side, side, step, heights, true };
        geometry.push_back({ 0, ground, {}, 1, Physics::Layer::Terrain });
    }
    const auto offset = geometry.front().mTransform.mPosition;
    const auto [low, high] = std::minmax_element(heights.begin(), heights.end());

    std::ifstream samples(std::filesystem::path(__FILE__).parent_path() / "references"
        / (config ? "land.txt" : "flat.txt"));
    auto desktop = Physics::WorldQueries::create("client");
    desktop->addClientTerrain({ side, side, step, heights, true }, { offset });
    Physics::Scene dedicated(geometry);
    int changes = 0;
    int mismatches = 0;
    const int first = config ? 0 : 30;
    const int end = config ? side - 1 : 32;
    for (const auto radius : { 0.f, 8.f })
    {
        int differences = 0;
        int desktopChanges = 0;
        int dedicatedChanges = 0;
        float worst = 0;
        for (int x = first; x < end; ++x)
            for (int y = first; y < end; ++y)
            {
                const Physics::Point from{ offset.mX + (x + 0.5f) * step, offset.mY + (y + 0.5f) * step, *high + 256 };
                const Physics::Point to{ from.mX, from.mY, *low - 256 };
                const Physics::Query query{ from, to, radius };
                int sx, sy;
                float sr, clientFraction, serverFraction;
                if (!(samples >> sx >> sy >> sr >> clientFraction >> serverFraction) || sx != x || sy != y || sr != radius)
                    throw std::runtime_error("Missing terrain control");
                const auto native = desktop->cast(query).value();
                const auto current = dedicated.cast(query).value();
                const auto distance = from.mZ - to.mZ;
                desktopChanges += !(std::abs(clientFraction - native.mFraction) * distance <= 0.1f);
                dedicatedChanges += !(std::abs(serverFraction - current.mFraction) * distance <= 0.1f);
                const float error = std::abs(native.mFraction - current.mFraction) * distance;
                if (error > 0.1f)
                    ++differences;
                if (!config || error > worst)
                    std::cout << "x=" << from.mX << " y=" << from.mY << " radius=" << radius
                              << " clientZ=" << native.mPosition.mZ
                              << " currentServerZ=" << current.mPosition.mZ << " distanceError=" << error << '\n';
                worst = std::max(worst, error);
            }
        std::cout << "radius=" << radius << " differences=" << differences << "/" << (end - first) * (end - first)
                  << " maxDistanceError=" << worst << '\n';
        mismatches += differences;
        std::cout << "Jolt radius=" << radius << " changed client=" << desktopChanges
                  << " changed server=" << dedicatedChanges << '\n';
        changes += desktopChanges + dedicatedChanges;
    }
    std::cout << "Client/server mismatches=" << mismatches << '\n';
    if (changes)
        throw std::runtime_error("Jolt terrain differs from the corresponding control");
    if (mismatches)
        throw std::runtime_error("Original client and server terrain queries disagree");
}
