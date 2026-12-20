#include <components/esm3/loadland.hpp>
#include <components/esmloader/interiordoor.hpp>
#include <components/network/content.hpp>
#include <components/network/worldsession.hpp>
#include <components/physics/cast.hpp>
#ifdef NUMIDIUM_JOLT_REPLAY
#include <components/physics/backend/jolt/runtime.hpp>
#include <components/physics/worldqueries.hpp>
#endif
#include <components/physics/scene.hpp>
#include <components/resource/collisionshape.hpp>

#include <BulletCollision/BroadphaseCollision/btDbvtBroadphase.h>
#include <BulletCollision/CollisionDispatch/btCollisionDispatcher.h>
#include <BulletCollision/CollisionDispatch/btDefaultCollisionConfiguration.h>
#include <BulletCollision/CollisionShapes/btHeightfieldTerrainShape.h>
#include <BulletCollision/CollisionShapes/btScaledBvhTriangleMeshShape.h>
#include <BulletCollision/CollisionShapes/btTriangleMesh.h>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace
{
    constexpr int side = ESM::Land::LAND_SIZE;
    constexpr int size = ESM::Land::REAL_SIZE;
    constexpr int step = size / (side - 1);

    struct Fixture
    {
        btDefaultCollisionConfiguration mConfig;
        btCollisionDispatcher mDispatcher{ &mConfig };
        btDbvtBroadphase mBroadphase;
        btCollisionWorld mWorld{ &mDispatcher, &mBroadphase, &mConfig };
        btCollisionObject mObject;

        Fixture(btCollisionShape& shape, const btVector3& origin)
        {
            mObject.setCollisionShape(&shape);
            mObject.setWorldTransform(btTransform(btQuaternion::getIdentity(), origin));
            mObject.setUserIndex(0);
            mWorld.addCollisionObject(&mObject);
        }

        ~Fixture() { mWorld.removeCollisionObject(&mObject); }

        Physics::Hit cast(const Physics::Query& query)
        {
            return Physics::cast(mWorld, query, btBroadphaseProxy::AllFilter).value();
        }
    };

    // Freeze the original 55ff6542b1 server construction separately from the shared geometry builder.
    void originalTerrain(btTriangleMesh& mesh, const std::vector<float>& heights)
    {
        const auto vertex = [&](int x, int y) {
            return btVector3(btScalar(x * step), btScalar(y * step), heights[x + y * side]);
        };
        for (int y = 0; y < side - 1; ++y)
            for (int x = 0; x < side - 1; ++x)
            {
                const auto a = vertex(x, y);
                const auto b = vertex(x + 1, y);
                const auto c = vertex(x + 1, y + 1);
                const auto d = vertex(x, y + 1);
                if ((x + y) % 2)
                {
                    mesh.addTriangle(a, b, d);
                    mesh.addTriangle(b, c, d);
                }
                else
                {
                    mesh.addTriangle(a, b, c);
                    mesh.addTriangle(a, c, d);
                }
            }
    }
}

// This diagnostic deliberately fails if the original client and server disagree.
// Keep the original fixtures independent of the new importer and query adapters.
void verifyTerrainParity(const char* config)
{
    std::vector<float> heights(side * side, 0.f);
    heights[31 + 31 * side] = 64.f;
    Physics::Geometry geometry;
    if (config)
    {
        const auto world = Network::Content::loadWorld(Network::Content::readConfig(config));
        const auto& cell = world.interior();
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

    // Match the graphical heightfield at 1643e55d60 and 55ff6542b1 on the installed Bullet SDK.
#if BT_BULLET_VERSION < 310
    const std::vector<btScalar> samples(heights.begin(), heights.end());
    btHeightfieldTerrainShape field(side, side, samples.data(), 1, *low, *high, 2, PHY_FLOAT, false);
#else
    btHeightfieldTerrainShape field(side, side, heights.data(), btScalar(*low), btScalar(*high), 2, false);
#endif
    field.setUseDiamondSubdivision(true);
    field.setLocalScaling({ step, step, 1 });
#if BT_BULLET_VERSION >= 289
    field.buildAccelerator();
#endif
    Fixture client(field, { offset.mX + size / 2, offset.mY + size / 2, (*low + *high) * 0.5f });
    btTriangleMesh mesh;
    originalTerrain(mesh, heights);
    btBvhTriangleMeshShape base(&mesh, true);
    btScaledBvhTriangleMeshShape scaled(&base, { 1, 1, 1 });
    Fixture original(scaled, { offset.mX, offset.mY, 0 });
    Physics::Scene server(geometry);
#ifdef NUMIDIUM_JOLT_REPLAY
    // Keep the original two controls and their strict disagreement below.
    Physics::Jolt::enableWorldQueries();
    auto desktop = Physics::WorldQueries::create("client");
    desktop->addClientTerrain({ side, side, step, heights, true }, { offset });
    Physics::Scene dedicated(geometry);
    int changes = 0;
#endif
    int regressions = 0;
    int mismatches = 0;
    const int first = config ? 0 : 30;
    const int end = config ? side - 1 : 32;
    for (const auto radius : { 0.f, 8.f })
    {
        int differences = 0;
#ifdef NUMIDIUM_JOLT_REPLAY
        int desktopChanges = 0;
        int dedicatedChanges = 0;
#endif
        float worst = 0;
        for (int x = first; x < end; ++x)
            for (int y = first; y < end; ++y)
            {
                const Physics::Point from{ offset.mX + (x + 0.5f) * step, offset.mY + (y + 0.5f) * step, *high + 256 };
                const Physics::Point to{ from.mX, from.mY, *low - 256 };
                const Physics::Query query{ from, to, radius };
                const auto native = client.cast(query);
                const auto before = original.cast(query);
                const auto current = server.cast(query).value();
#ifdef NUMIDIUM_JOLT_REPLAY
                const auto differs = [&](const Physics::Hit& reference, const std::optional<Physics::Hit>& result) {
                    return !result || !(std::abs(reference.mFraction - result->mFraction) * (from.mZ - to.mZ) <= 0.1f);
                };
                desktopChanges += differs(native, desktop->cast(query));
                dedicatedChanges += differs(before, dedicated.cast(query));
#endif
                if (before.mPosition != current.mPosition || before.mNormal != current.mNormal
                    || before.mFraction != current.mFraction || before.mBodyId != current.mBodyId)
                    ++regressions;
                const float error = std::abs(native.mFraction - before.mFraction) * (from.mZ - to.mZ);
                if (error > 0.1f)
                    ++differences;
                if (!config || error > worst)
                    std::cout << "x=" << from.mX << " y=" << from.mY << " radius=" << radius
                              << " clientZ=" << native.mPosition.mZ << " originalServerZ=" << before.mPosition.mZ
                              << " currentServerZ=" << current.mPosition.mZ << " distanceError=" << error << '\n';
                worst = std::max(worst, error);
            }
        std::cout << "radius=" << radius << " differences=" << differences << "/" << (end - first) * (end - first)
                  << " maxDistanceError=" << worst << '\n';
        mismatches += differences;
#ifdef NUMIDIUM_JOLT_REPLAY
        std::cout << "Jolt radius=" << radius << " changed client=" << desktopChanges
                  << " changed server=" << dedicatedChanges << '\n';
        changes += desktopChanges + dedicatedChanges;
#endif
    }
    std::cout << "Server regressions=" << regressions << " original client/server mismatches=" << mismatches << '\n';
#ifdef NUMIDIUM_JOLT_REPLAY
    if (changes)
        throw std::runtime_error("Jolt terrain differs from the corresponding control");
#endif
    if (regressions)
        throw std::runtime_error("Terrain differs from the original server");
    if (mismatches)
        throw std::runtime_error("Original client and server terrain queries disagree");
}
