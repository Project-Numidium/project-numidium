#include "prediction.hpp"
#include <components/misc/vector.hpp>

#include <apps/numidium/mwphysics/workerqueries.hpp>
#include <components/physics/backend/jolt/runtime.hpp>

#include <components/esmloader/worldcontent.hpp>
#include <components/luav2/bundle.hpp>
#include <components/network/content.hpp>
#include <components/physics/backend/jolt/scene.hpp>
#include <components/physics/characterworld.hpp>
#include <components/physics/scene.hpp>

#include <algorithm>
#include <limits>
#include <numbers>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace
{
    using namespace Physics;

    Body box(std::uint32_t id, Point center, Point half, double yaw = 0)
    {
        auto shape = std::make_shared<Resource::CollisionShape>();
        shape->mRoot = Box{ half };
        return { id, shape, { center, { 0, 0, static_cast<float>(std::sin(yaw / 2)),
            static_cast<float>(std::cos(yaw / 2)) } } };
    }

    struct Worlds
    {
        Scene mServer;
        Jolt::Scene mJolt;

        explicit Worlds(const Geometry& geometry)
            : mServer(geometry)
        {
            for (const auto& body : geometry)
                mJolt.add(body.mId, *body.mShape, body.mTransform, body.mLayer, body.mScale);
        }
    };

    // Exercise the graphical worker path independently of both pre-existing probes.
    class WorkerWorld final : public CharacterWorld
    {
        const std::uint32_t mPlayer = 0;
        MWPhysics::ClientQueries<std::uint32_t> mRegistry{ Jolt::createWorldQueries("worker-probe") };
        std::unique_ptr<MWPhysics::WorkerQueries<std::uint32_t>> mStep;

    public:
        WorkerWorld(const Geometry& geometry, Point start)
        {
            for (const auto& body : geometry)
                mRegistry.add(body.mId, MWPhysics::CollisionType_World, MWPhysics::CollisionType_Actor,
                    *body.mShape, body.mTransform, body.mScale);
            mRegistry.sync(mPlayer, MWPhysics::CollisionType_Actor, MWPhysics::CollisionType_World,
                { start }, { 16, 16, 60 }, true);
            mStep = std::make_unique<MWPhysics::WorkerQueries<std::uint32_t>>(mRegistry, std::nullopt);
        }

        CharacterHit sweep(const Misc::Vec3f& from, const Misc::Vec3f& to, bool shortTrace = false) const override
        {
            return mStep->trace(mPlayer, from, to, shortTrace, false, [](auto&, auto, auto) {
                throw std::runtime_error("Unexpected projectile in worker probe");
            });
        }

        std::uint32_t placement(BodyHandle handle) const { return *mStep->owner(handle); }

        bool check(const Query& q, const std::optional<Hit>& expected) const
        {
            const Misc::Vec3f from(q.mFrom.mX, q.mFrom.mY, q.mFrom.mZ);
            const Misc::Vec3f to(q.mTo.mX, q.mTo.mY, q.mTo.mZ);
            auto result = sweep(from, to);
            if (expected ? result.mObject && placement(result.mObject) == expected->mBodyId
                        && std::abs(result.mFraction - expected->mFraction) * (to - from).length() <= 0.1f
                         : !result.mObject)
                return true;
            std::cout << "FAIL worker sweep fraction=" << result.mFraction << " expected="
                      << (expected ? expected->mFraction : 1) << '\n';
            return false;
        }
    };

    void show(Point p)
    {
        std::cout << '(' << p.mX << ',' << p.mY << ',' << p.mZ << ')';
    }

    template <class World>
    auto trace(const World& world, const Query& query)
    {
        const auto hit = world.cast(query);
        std::cout << "  ";
        show(query.mFrom);
        std::cout << " -> ";
        show(query.mTo);
        if (hit)
        {
            std::cout << " body=" << hit->mBodyId.value() << " fraction=" << hit->mFraction << " contact=";
            show(hit->mPosition);
            std::cout << " normal=";
            show(hit->mNormal);
        }
        else
            std::cout << " miss";
        std::cout << '\n';
        return hit;
    }

    bool movement(const char* name, const Geometry& geometry, Misc::Vec3f feet, Misc::Vec3f input, int ticks,
        const Misc::Vec3f& expected)
    {
        Worlds worlds(geometry);
        const auto run = [&](const auto& scene, const char* label) {
            std::cout << name << ' ' << label << '\n';
            CharacterSettings settings;
            settings.mExtraSteps = true;
            CharacterMotion actor;
            actor.mPosition = feet;
            actor.mIsOnGround = true;
            const Cast cast = [&](const Query& q) { return trace(scene, q); };
            const SweepWorld world(cast, settings, {});
            std::vector<CharacterMotion> samples;
            for (int i = 0; i < ticks; ++i)
            {
                actor.mStandingOn = {};
                moveCharacter(world, settings, actor, characterVelocity(actor, input, 0, 0), 1.f / 60);
                samples.push_back(actor);
            }
            std::cout << "  feet=";
            show({ actor.mPosition.x(), actor.mPosition.y(), actor.mPosition.z() });
            std::cout << '\n';
            return samples;
        };
        const auto a = run(worlds.mServer, "server scene");
        const auto b = run(worlds.mJolt, "Jolt");
        const bool endpoint = (b.back().mPosition - expected).length() <= 0.1f;
        std::optional<WorkerWorld> worker;
        CharacterMotion graphical;
        CharacterSettings settings;
        if (std::string_view(name).starts_with("rug-"))
        {
            worker.emplace(geometry, Point{ feet.x(), feet.y(), feet.z() + 60 });
            settings.mExtraSteps = true;
            graphical.mPosition = feet;
            graphical.mIsOnGround = true;
        }
        for (std::size_t i = 0; i < a.size(); ++i)
        {
            const auto& left = a[i];
            const auto& right = b[i];
            if (worker)
            {
                graphical.mStandingOn = {};
                moveCharacter(*worker, settings, graphical, characterVelocity(graphical, input, 0, 0), 1.f / 60);
                if (!((left.mPosition - graphical.mPosition).length() <= 0.1f)
                    || left.mIsOnGround != graphical.mIsOnGround || left.mIsOnSlope != graphical.mIsOnSlope
                    || bool(left.mStandingOn) != bool(graphical.mStandingOn)
                    || (left.mStandingOn
                        && worlds.mServer.placement(left.mStandingOn) != worker->placement(graphical.mStandingOn)))
                {
                    std::cout << "FAIL worker " << name << " tick=" << i << '\n';
                    return false;
                }
            }
            if (!((left.mPosition - right.mPosition).length() <= 0.1f)
                || left.mIsOnGround != right.mIsOnGround || left.mIsOnSlope != right.mIsOnSlope
                || bool(left.mStandingOn) != bool(right.mStandingOn)
                || (left.mStandingOn
                    && worlds.mServer.placement(left.mStandingOn) != worlds.mJolt.placement(right.mStandingOn)))
                return false;
        }
        return endpoint;
    }

    // Distinguish ordering effects from changes at adjacent representable coordinates.
    // Diagnostic only. The unmodified casting and movement checks below decide parity.
    void sensitivity(Geometry geometry, const Query& query)
    {
        for (int order = 0; order < (geometry.size() > 1 ? 2 : 1); ++order)
        {
            if (order)
                std::reverse(geometry.begin(), geometry.end());
            Worlds worlds(geometry);
            const auto id = [](const auto& hit) { return hit ? std::to_string(hit->mBodyId.value()) : "miss"; };
            std::cout << "Sensitivity " << (order ? "reversed" : "original") << " (center, -Y, +Y, -Z, +Z)";
            for (int step : { 0, -1, 1, -2, 2 })
            {
                auto q = query;
                if (step)
                {
                    auto& value = std::abs(step) == 1 ? q.mFrom.mY : q.mFrom.mZ;
                    auto& end = std::abs(step) == 1 ? q.mTo.mY : q.mTo.mZ;
                    const float next = std::nextafter(value, std::copysign(std::numeric_limits<float>::infinity(), float(step)));
                    end += next - value;
                    value = next;
                }
                std::cout << ' ' << id(worlds.mServer.cast(q)) << '/' << id(worlds.mJolt.cast(q));
            }
            std::cout << '\n';
        }
    }

    // Saved control results for these small probes remain independent of both live Jolt paths.
    bool paired(const Geometry& geometry, const Query& query, unsigned placement, float fraction)
    {
        Worlds worlds(geometry);
        std::cout << "Combined, then each placement independently (server scene followed by Jolt)\n";
        const auto a = trace(worlds.mServer, query);
        const auto b = trace(worlds.mJolt, query);
        for (const auto& body : geometry)
        {
            const BodyFilter accept = [&](std::uint32_t id) { return id == body.mId; };
            auto isolated = query;
            isolated.mFilter = &accept;
            trace(worlds.mServer, isolated);
            trace(worlds.mJolt, isolated);
        }
        if (a && b && (a->mBodyId != b->mBodyId || b->mBodyId != placement))
            sensitivity(geometry, query);
        return a && b && a->mBodyId == b->mBodyId && b->mBodyId == placement
            && std::max(std::abs(a->mFraction - b->mFraction), std::abs(b->mFraction - fraction)) * std::hypot(query.mFrom.mX - query.mTo.mX,
                query.mFrom.mY - query.mTo.mY, query.mFrom.mZ - query.mTo.mZ) <= 0.1f;
    }

    // Regression from turning uphill on the Seyda Neen slope. Reproduce the
    // first stationary tick independently of the bridge and other placements.
    bool slopeEscape(const Scene& scene, Point feet)
    {
        CharacterSettings settings;
        settings.mExtraSteps = true;
        settings.mUpwardEscape = 0.004f;
        const Cast cast = [&](const Query& query) { return scene.cast(query); };
        const SweepWorld world(cast, settings, {});
        if (!world.supported(feet))
            return false;
        for (const auto& velocity : { Misc::Vec3f(0, -140, 0), Misc::Vec3f(0, 140, 0), Misc::Vec3f(0, 0, 350) })
        {
            CharacterMotion actor;
            actor.mPosition = { feet.mX, feet.mY, feet.mZ };
            actor.mIsOnGround = true;
            for (int tick = 0; tick < 12; ++tick)
            {
                auto input = velocity;
                if (tick > 0)
                    input.z() = 0;
                moveCharacter(world, settings, actor, characterVelocity(actor, input, 0, 0), 1.f / 60);
            }
            if (velocity.z() > 0)
            {
                if (actor.mPosition.z() < feet.mZ + 10 || actor.mIsOnGround)
                    return false;
            }
            else if ((actor.mPosition.y() - feet.mY) * std::copysign(1.f, velocity.y()) < 20 || !actor.mIsOnGround)
                return false;
        }
        return true;
    }

    bool verifyVelothiRim(const Cast& cast, CharacterSettings settings)
    {
        // WeirdJump: the vertical end face and entrance platform meet under the player's feet.
        settings.mRadius = 29.28f;
        settings.mHeight = 133;
        const SweepWorld world(cast, settings, {});
        constexpr float yaw = 0.5584216f;
        for (const int rate : { 30, 60, 120 })
            for (const float speed : { 90.f, 154.552f, 270.f })
                for (int duration = 1; duration <= 15; ++duration)
                {
                    CharacterMotion actor{ .mPosition = { -799, -66164, 612 } };
                    RecoveryState recovery;
                    for (int tick = -3; tick < duration + 60; ++tick)
                    {
                        const auto& feet = actor.mPosition;
                        if (!world.supported({ feet.x(), feet.y(), feet.z() }))
                            return false;
                        actor.mIsOnGround = true;
                        const Misc::Vec3f input(0, tick >= 0 && tick < duration ? speed : 0.f, 0);
                        recoverCharacter(world, settings, actor, recovery, input, yaw, 0);
                        moveCharacter(world, settings, actor, characterVelocity(actor, input, yaw, 0), 1.f / rate);
                        if (!actor.mIsOnGround || actor.mIsOnSlope || actor.mInertia.z() != 0)
                        {
                            std::cerr << "Velothi rim lost support at " << rate << " Hz, speed " << speed
                                      << ", duration " << duration << ", tick " << tick << '\n';
                            return false;
                        }
                    }
                }
        return true;
    }

    bool installed(const char* config)
    {
        const auto world = Network::Content::loadWorld(Network::Content::readConfig(config));
        const auto& cell = world.worldContent();
        if (!cell)
            throw std::invalid_argument("No cell loaded");
        // The probe origin can be a third placement whose bounds define the vertical segment.
        const auto probe = [&](std::uint32_t origin, std::uint32_t target, std::uint32_t occluder, float fraction) {
            Geometry pair;
            const Body* anchor = nullptr;
            for (const auto& body : cell->mGeometry)
            {
                if (body.mId == target || body.mId == occluder)
                    pair.push_back(body);
                if (body.mId == origin)
                    anchor = &body;
            }
            if (pair.size() != 2 || !anchor)
                throw std::invalid_argument("Expected the baseline Census Office or Seyda Neen cell");
            Scene scene({ *anchor });
            const auto bounds = scene.getBounds(scene.handle(origin)).value();
            const Point from{ (bounds.mMin.mX + bounds.mMax.mX) / 2, (bounds.mMin.mY + bounds.mMax.mY) / 2,
                bounds.mMax.mZ + 128 };
            std::cout << "Placement " << origin << '\n';
            const bool pass = paired(pair, { from, { from.mX, from.mY, bounds.mMin.mZ - 128 }, 8 }, target, fraction);
            std::cout << (pass ? "OK " : "FAIL ") << origin << '\n';
            return pass;
        };
        if (cell->mCellName == "Andrano Ancestral Tomb")
        {
            // Joined stairs by the left wall. Exercise both collision orders
            // (wall first and riser first), then descend across the same join.
            Scene scene(cell->mGeometry);
            const Cast cast = [&](const Query& query) { return scene.cast(query); };
            CharacterSettings settings;
            settings.mExtraSteps = true;
            settings.mUpwardEscape = 0.004f;
            const SweepWorld stairs(cast, settings, {});
            // Just downhill of the join, pushing into the wall and releasing
            // could leave the hull unable to separate in any direction.
            for (const auto& [degrees, ticks] : { std::pair{ 180.f, 8 }, std::pair{ 187.f, 1 } })
            {
                CharacterMotion actor{ .mPosition = { 2211, 7478, 14272 } };
                RecoveryState recovery;
                const auto advance = [&](Misc::Vec3f input) {
                    const auto& feet = actor.mPosition;
                    actor.mIsOnGround = stairs.supported({ feet.x(), feet.y(), feet.z() });
                    actor.mIsOnSlope = false;
                    recoverCharacter(stairs, settings, actor, recovery, input, 0, 0);
                    moveCharacter(stairs, settings, actor, characterVelocity(actor, input, 0, 0), 1.f / 60);
                };
                const float yaw = degrees * std::numbers::pi_v<float> / 180;
                for (int tick = 0; tick < 3; ++tick)
                    advance({});
                for (int tick = 0; tick < ticks; ++tick)
                    advance({ 154.552f * std::sin(yaw), 154.552f * std::cos(yaw), 0 });
                for (int tick = 0; tick < 3; ++tick)
                    advance({});
                const float y = actor.mPosition.y();
                for (int tick = 0; tick < 4; ++tick)
                    advance({ 0, 150, 0 });
                if (actor.mPosition.y() - y < 9 || !actor.mIsOnGround || actor.mIsOnSlope)
                    throw std::runtime_error("Failed to walk away from the Andrano stair wall");
            }
            // A replicated position on the connector must still count as supported
            // when the following tick reconstructs the grounded state.
            const Point connector{ 2183.880615f, 7603.509277f, 14283.01953f };
            if (!stairs.supported(connector))
                return false;
            auto limited = settings;
            limited.mStepUp = 8;
            if (SweepWorld(cast, limited, {}).supported(connector))
                return false;
            for (float degrees : { 210.f, 230.f, 260.f, 270.f, 325.f })
            {
                CharacterMotion actor{ .mPosition = { 2192, 7478, 14273 }, .mIsOnGround = true };
                RecoveryState recovery;
                const float yaw = degrees * std::numbers::pi_v<float> / 180;
                for (int tick = 0; tick < 200; ++tick)
                {
                    const Misc::Vec3f input(0, tick < 3 ? 0.f : tick < 85 ? 154.552f : -154.552f, 0);
                    const auto& feet = actor.mPosition;
                    actor.mIsOnGround = stairs.supported({ feet.x(), feet.y(), feet.z() });
                    if (!actor.mIsOnGround)
                        return false;
                    const float previous = actor.mPosition.z();
                    recoverCharacter(stairs, settings, actor, recovery, input, yaw, 0);
                    moveCharacter(stairs, settings, actor, characterVelocity(actor, input, yaw, 0), 1.f / 60);
                    if (!actor.mIsOnGround || actor.mIsOnSlope || (tick == 84 && actor.mPosition.z() < 14320)
                        || std::abs(previous - actor.mPosition.z()) > 4)
                    {
                        std::cerr << "Stair traversal failed at " << degrees << " degrees, tick " << tick << '\n';
                        return false;
                    }
                }
                if (actor.mPosition.x() <= 2192)
                    return false;
            }
            return true;
        }
        if (cell->mCellName == "Esm3ExteriorCell:-1:-9")
        {
            // Velothi entrance near Seyda Neen. Align with the platform edge,
            // test walking both toward and away from the drop.
            Scene scene(cell->mGeometry);
            const Cast cast = [&](const Query& query) { return scene.cast(query); };
            CharacterSettings settings;
            settings.mExtraSteps = true;
            settings.mUpwardEscape = 0.004f;
            if (!verifyVelothiRim(cast, settings))
                return false;
            const SweepWorld ledge(cast, settings, {});
            for (float yaw : { 0.64159453f, 0.64577182f })
            {
                for (float direction : { 1.f, -1.f })
                {
                    CharacterMotion actor{ .mPosition = { -700, -66229, 612 }, .mIsOnGround = true };
                    RecoveryState recovery;
                    for (int tick = 0; tick < 32; ++tick)
                    {
                        const Misc::Vec3f input(0, tick < 3 ? 0.f : direction * 154.552f, 0);
                        recoverCharacter(ledge, settings, actor, recovery, input, yaw, 0);
                        moveCharacter(ledge, settings, actor, characterVelocity(actor, input, yaw, 0), 1.f / 60);
                    }
                    if ((actor.mPosition.y() + 66229) * direction < 40 || recovery.mAttempts >= RecoveryState::maxAttempts)
                        return false;
                }
            }

            // The edge must not mask another obstruction above the same feet.
            Geometry covered = cell->mGeometry;
            covered.push_back(box(1, { -700, -66229, 737.50116f }, { 40, 40, 1 }));
            const Scene ceiling(covered);
            Query rise{ { -700, -66229, 671.50116f }, { -700, -66229, 705.50116f }, 16, 120, false, true };
            rise.mUpwardEscape = settings.mUpwardEscape;
            const auto hit = ceiling.cast(rise);
            return hit && hit->mBodyId == 1 && std::abs(hit->mFraction * 34 - 5) < 0.01f;
        }
        if (cell->mCellName == "Imperial Prison Ship")
        {
            // AITravel on the deck and its 40-degree ramp. The guard must be able
            // to rise from touching the floor without losing downward support.
            Scene scene(cell->mGeometry);
            bool pass = true;
            for (Point start : { Point{ 36.011646f, 814.838562f, 174.795532f },
                     Point{ 8.454105f, 1143.186768f, -30.111610f },
                     Point{ -108.648064f, 1187.776489f, 174.220749f } })
            {
                for (float dz : { -2.f, 2.f })
                {
                    const Point end{ start.mX, start.mY, start.mZ + dz };
                    const auto hit = trace(scene, { start, end, 29.28f, 133, false, true });
                    if (dz < 0)
                        pass &= hit && hit->mNormal.mZ > 0 && hit->mFraction * -dz <= 0.1f;
                    else
                        pass &= !hit;
                }
            }
            return pass;
        }
        if (cell->mCellName == "Balmora, Guild of Mages")
        {
            // First divergent player hull on the walk / run-back loopback route.
            for (const auto& body : cell->mGeometry)
            {
                if (body.mId != 56841)
                    continue;
                Worlds worlds({ body });
                std::cout << "Placement " << body.mId << ' ' << body.mShape->mFileName << '\n';
                const Point start{ -467, -298.409882f, -189.709869f };
                bool pass = true;
                const Geometry rug{ body };
                const WorkerWorld worker(rug, start);
                for (Point end : { Point{ -467, -302.25528f, start.mZ }, Point{ start.mX, start.mY, start.mZ + 2 },
                         Point{ start.mX, start.mY, start.mZ + 34 }, Point{ start.mX, start.mY, start.mZ + 0.4f },
                         Point{ start.mX, start.mY, start.mZ - 64 } })
                {
                    const Query query{ start, end, 16, 120, false, true };
                    const auto a = trace(worlds.mServer, query);
                    pass &= worker.check(query, a);
                    const auto b = trace(worlds.mJolt, query);
                    const float distance = std::hypot(end.mY - start.mY, end.mZ - start.mZ);
                    if (a.has_value() != b.has_value()
                        || (a && (a->mBodyId != b->mBodyId || std::abs(a->mFraction - b->mFraction) * distance > 0.1f)))
                        pass = false;
                }
                const Query approach{ { start.mX, start.mY, start.mZ + 10 }, { start.mX, start.mY, start.mZ - 20 },
                    16, 120, false, true };
                const auto a = trace(worlds.mServer, approach);
                pass &= worker.check(approach, a);
                const auto b = trace(worlds.mJolt, approach);
                pass = pass && a && b && std::abs(a->mFraction - b->mFraction) * 30 <= 0.1f;
                const auto check = [&](const char* name, const Geometry& geometry, Query query,
                                       std::optional<std::uint32_t> expected) {
                    Worlds pair(geometry);
                    const auto left = trace(pair.mServer, query);
                    pass &= WorkerWorld(geometry, query.mFrom).check(query, left);
                    const auto right = trace(pair.mJolt, query);
                    const auto length = std::hypot(query.mTo.mX - query.mFrom.mX,
                        query.mTo.mY - query.mFrom.mY, query.mTo.mZ - query.mFrom.mZ);
                    const bool ok = expected ? left && right && left->mBodyId == expected && right->mBodyId == expected
                            && std::abs(left->mFraction - right->mFraction) * length <= 0.1f
                                             : !left && !right;
                    std::cout << (ok ? "OK " : "FAIL ") << name << '\n';
                    pass &= ok;
                };
                const auto wall = box(2, { start.mX, -370, start.mZ }, { 60, 4, 100 });
                // Both controls see the far edge of this rug at a positive fraction on a
                // horizontal sweep. Keep that obstruction and clear it on the rising path.
                const Point across{ start.mX, -420, start.mZ + 4 };
                const Query backwards{ start, { start.mX, -420, start.mZ }, 16, 120, false, true };
                check("rug-far-edge", { body }, backwards, body.mId);
                pass &= worlds.mJolt.cast(backwards).value().mFraction > 0;
                check("rug-backward", { body }, { start, across, 16, 120, false, true }, {});
                check("rug-next-wall", { body, wall }, { start, across, 16, 120, false, true }, 2);
                check("rug-next-wall-reversed", { wall, body }, { start, across, 16, 120, false, true }, 2);
                const Point jump{ start.mX, start.mY, start.mZ + 90 };
                check("rug-jump", { body }, { start, jump, 16, 120, false, true }, {});
                const auto ceiling = box(3, { start.mX, start.mY, start.mZ + 110 }, { 60, 60, 4 });
                check("rug-next-ceiling", { body, ceiling }, { start, jump, 16, 120, false, true }, 3);
                const Point below{ start.mX, start.mY, start.mZ - 1 };
                check("rug-landing", { body }, { jump, below, 16, 120, false, true }, body.mId);
                const auto floor = box(4, { start.mX, start.mY, start.mZ - 72 }, { 500, 500, 4 });
                const auto walk = [&](const char* name, float y, float z, float speed, const Misc::Vec3f& end) {
                    const bool ok = movement(name, { body, floor }, { start.mX, y, z }, { 0, speed, 0 }, 70, end);
                    std::cout << (ok ? "OK " : "FAIL ") << name << '\n';
                    pass &= ok;
                };
                walk("rug-walk-off", start.mY, start.mZ - 60, -120, { -467, -438.409882f, -256.709869f });
                walk("rug-step-on", -420, start.mZ - 67, 120, { -467, -280, -248.709869f });
                const Query embedded{ below, below, 16, 120, true, true };
                const bool overlap = worlds.mServer.cast(embedded).has_value() && worlds.mJolt.cast(embedded).has_value();
                std::cout << (overlap ? "OK " : "FAIL ") << "rug-overlap\n";
                pass &= overlap;
                std::cout << (pass ? "OK " : "FAIL ") << "guild-runback\n";
                return pass;
            }
            throw std::invalid_argument("Missing Guild of Mages collision placement");
        }
        if (cell->mLand)
        {
            const bool window = probe(113846, 113846, 113825, 0.344581336f);
            const bool plank = probe(113980, 113973, 113828, 0.155903146f);
            const bool door = probe(113833, 113829, 113832, 0.f);
            // Approaching and returning from the dock. The guard must rise
            // from contact but retain support and genuine initial overlaps.
            const Scene scene(cell->mGeometry);
            bool dock = true;
            for (Point start : { Point{ -9320.558594f, -72840.851562f, 151.262573f },
                     Point{ -9859.441406f, -72533.953125f, 165.498520f } })
            {
                const auto vertical = [&](float offset, float dz) {
                    Point from = start;
                    from.mZ += offset;
                    return trace(scene, { from, { from.mX, from.mY, from.mZ + dz }, 16, 120, false, true });
                };
                const auto floor = vertical(0, -2);
                const auto rise = vertical(0, 2);
                const auto overlap = vertical(-0.1f, 2);
                dock &= floor && floor->mFraction == 0 && floor->mNormal.mZ > 0 && !rise
                    && overlap && overlap->mFraction == 0;
            }
            std::cout << (dock ? "OK " : "FAIL ") << "dock-guard\n";
            Geometry terrain;
            for (const auto& body : cell->mGeometry)
                if (body.mLayer == Layer::Terrain)
                    terrain.push_back(body);
            constexpr Point turn{ -11558, -69835.09375f, 189.51611328125f };
            const bool slope = slopeEscape(scene, turn);
            // A second rim contact occurs on the diagonal route underneath the scenery.
            const Scene ground(terrain);
            const bool isolated = terrain.size() == 1 && slopeEscape(ground, turn)
                && slopeEscape(ground, { -11521.69140625f, -69871.359375f, 207.650421142578125f });
            std::cout << (slope ? "OK " : "FAIL ") << "uphill-turn\n";
            std::cout << (isolated ? "OK " : "FAIL ") << "uphill-turn-terrain\n";
            return window && plank && door && dock && slope && isolated;
        }
        const bool chair = probe(119628, 119628, 119507, 0.386231631f);
        const bool pillar = probe(481437, 481431, 481434, 0.24231869f);
        return chair && pillar;
    }
}

void traceWorkerStanding()
{
    std::cout << std::setprecision(9) << "startY,tick,x,y,z,ground,GetStandingPC_A,GetStandingPC_B\n";
    for (float y : { -32.f, -0.125f, 0.f, 0.125f, 32.f })
    {
        const Geometry geometry{ box(1, { 0, -32, -4 }, { 64, 32, 4 }), box(2, { 0, 32, -4 }, { 64, 32, 4 }) };
        WorkerWorld worker(geometry, { 0, y, 61 });
        CharacterSettings settings;
        settings.mExtraSteps = true;
        CharacterMotion actor;
        actor.mIsOnGround = true;
        actor.mPosition = { 0, y, 1 };
        for (int tick = 0; tick < 3; ++tick)
        {
            actor.mStandingOn = {};
            moveCharacter(worker, settings, actor, {}, 1.f / 60);
            const auto id = actor.mStandingOn ? worker.placement(actor.mStandingOn) : 0;
            const auto& p = actor.mPosition;
            std::cout << y << ',' << tick << ',' << p.x() << ',' << p.y() << ',' << p.z() << ','
                      << actor.mIsOnGround << ',' << (id == 1) << ',' << (id == 2) << '\n';
        }
    }
}

void verifyJoltPrediction()
{
    using namespace Network;
    auto cell = std::make_shared<EsmLoader::WorldContent>();
    cell->mCellName = "Prediction";
    cell->mGeometry = { box(1, { 0, 0, -4 }, { 512, 512, 4 }) };
    WorldSession initial({}, DoorState{}, {}, std::make_shared<LuaV2::Bundle>(), {}, cell);
    const auto reference = PhysicsParity::verifyPrediction(initial, 20, 0, 0.231f, [](WorldSession&, bool) {});
    for (int fps : { 15, 30, 60, 144, 240 })
    {
        for (unsigned delay : { 0u, 3u })
        {
            unsigned clientSweeps = 0;
            unsigned serverSweeps = 0;
            const auto setup = [&](WorldSession& session, bool client) {
                auto scene = std::make_shared<Physics::Jolt::Scene>();
                for (const auto& body : cell->mGeometry)
                    scene->add(body.mId, *body.mShape, body.mTransform, body.mLayer, body.mScale);
                auto& graph = *session.graph();
                graph.mCast = [scene, client, &clientSweeps, &serverSweeps](const Physics::Query& query) {
                    if (query.mCylinder && !query.mOverlap)
                    {
                        if (client)
                            ++clientSweeps;
                        else
                            ++serverSweeps;
                    }
                    return scene->cast(query);
                };
                graph.mCellCasts.at(graph.mPhysicsCell) = graph.mCast;
            };
            const auto result = PhysicsParity::verifyPrediction(initial, fps, delay, 0.231f, setup);
            if (clientSweeps < 120 || serverSweeps < 120)
                throw std::runtime_error("Movement missed the Jolt provider");
            if (!((result - reference).length() < 0.01f))
                throw std::runtime_error("Jolt prediction endpoint diverged from server scene");
            std::cout << "Jolt cylinder sweeps client=" << clientSweeps << " server=" << serverSweeps << '\n';
        }
    }
}

int compareJoltProbes(const char* config)
{
    std::cout << std::setprecision(9);
    int failures = 0;
    const auto record = [&](const char* name, bool pass) {
        std::cout << (pass ? "OK " : "FAIL ") << name << '\n';
        failures += !pass;
    };
    if (config)
        record("installed", installed(config));
    else
    {
        const auto floor = box(1, { 0, 0, -4 }, { 8192, 8192, 4 });
        record("stairs", movement("stairs", { floor, box(2, { 0, 80, 8 }, { 80, 24, 8 }) },
            { 0, 40, 1 }, { 0, 100, 0 }, 1, { 0, 39.7999992f, 1 }));
        record("stair-approach", movement("approach", { floor, box(2, { 0, 80, 8 }, { 80, 24, 8 }) },
            { 0, 38.3333321f, 1 }, { 0, 100, 0 }, 2, { 0, 39.7999992f, 1 }));
        // Sweep along the same tangent at neighboring heights. Retain the reference
        // classification for both directions, including when both casts miss.
        const Worlds riser({ box(2, { 0, 80, 8 }, { 80, 24, 8 }) });
        for (int z = 60; z <= 65; ++z)
        {
            for (float delta : { 34.f, -64.f })
            {
                const Query q{ { 0, 40, float(z) }, { 0, 40, z + delta }, 16, 120, false, true };
                const auto a = trace(riser.mServer, q);
                const auto b = trace(riser.mJolt, q);
                const bool expected = delta > 0 ? (z == 61 || z == 63 || z == 64) : z == 62;
                if (a.has_value() != b.has_value() || b.has_value() != expected)
                    sensitivity({ box(2, { 0, 80, 8 }, { 80, 24, 8 }) }, q);
                record("tangent", a.has_value() == b.has_value() && b.has_value() == expected
                    && (!b || (b->mBodyId == 2 && std::abs(b->mFraction * delta) <= 0.1f))
                    && (!a || (a->mBodyId == b->mBodyId && std::abs((a->mFraction - b->mFraction) * delta) <= 0.1f)));
            }
        }
        const Geometry seam{ box(1, { 0, -450, -4 }, { 512, 512, 4 }),
            box(2, { 0, 574, -4 }, { 512, 512, 4 }) };
        for (const auto& [y, id] : { std::pair{ 51.6666756f, 2u }, { 53.3333435f, 1u }, { 55.0000114f, 1u },
                 { 56.6666794f, 2u } })
            record("seam", paired(seam, { { 0, y, 61 }, { 0, y, -3 }, 16, 120, false, true }, id, 1.f / 64));
        // The sphere begins embedded in the upper surface. Leaving it must still
        // find the lower surface, while motion into it should report fraction zero.
        const Geometry slabs{ floor, box(2, { 0, 0, 104 }, { 64, 64, 4 }) };
        record("sphere-leaving", paired(slabs, { { 0, 0, 95 }, { 0, 0, -20 }, 8 }, 1, 0.756521761f));
        record("sphere-entering", paired(slabs, { { 0, 0, 95 }, { 0, 0, 120 }, 8 }, 2, 0.f));
        const auto left = box(2, { -47, 80, 80 }, { 32, 4, 80 });
        const auto right = box(3, { 47, 80, 80 }, { 32, 4, 80 });
        const Query enter{ { 0, 70.0000076f, 61 }, { 0, 71.6666718f, 61 }, 16, 120, false, true };
        record("doorway-order", paired({ floor, left, right }, enter, 2, 0.27901718f));
        record("doorway-reversed", paired({ floor, right, left }, enter, 2, 0.27901718f));
        record("blocked", movement("blocked", { floor, left, right }, { 0, 70.0000076f, 1 }, { 0, 100, 0 }, 2, { -0.054167442f, 69.9071655f, 1 }));
        record("corner", movement("corner", { floor, box(2, { 50, 100, 80 }, { 4, 260, 80 }),
            box(3, { 0, 100, 80 }, { 128, 4, 80 }, -0.45) }, { 29.658577f, 62.4644432f, 1 }, { 90, 90, 0 }, 1, { 29.5715828f, 63.0819931f, 1 }));
    }
    return failures != 0;
}
