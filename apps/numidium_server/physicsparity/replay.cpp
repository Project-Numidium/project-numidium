// One controlled input stream, compiled against each reference separately.
// Input is local desired velocity (after game rules), positions are at the feet.
#include <Luau/Compiler.h>
#include <components/misc/rotation.hpp>
#include <components/misc/vector.hpp>
#include <components/network/content.hpp>
#include <components/physics/backend/jolt/runtime.hpp>
#include <components/physics/backend/jolt/scene.hpp>
#include <components/physics/characterworld.hpp>
#include <deque>
#include <fstream>
#include <iterator>
#include <lua.h>
#include <lualib.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <limits>
#include <memory>
#include <numbers>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>


namespace
{
    using Vec = Misc::Vec3f;
    using Clock = std::chrono::steady_clock;
    constexpr float dt = 1.f / 60;

    struct Scenario
    {
        std::string_view mName;
        Vec mInput;
        Vec mStart{ 0, 0, 1 };
        int mTicks = 120;
    };

    struct Fixture
    {
        using Body = Physics::BodyHandle;
        Physics::Jolt::Scene mWorld;
        std::deque<Body> mHandles;

        static Misc::Rotation rotation(Misc::Vec3d axis, double angle) { return Misc::Rotation(angle, axis); }

        Body& box(int id, Misc::Vec3d center, Misc::Vec3d half, Misc::Rotation q = {})
        {
            Resource::CollisionShape shape;
            shape.mRoot = Physics::Box{ { float(half.x()), float(half.y()), float(half.z()) } };
            return mHandles.emplace_back(mWorld.add(id, shape, { { float(center.x()), float(center.y()), float(center.z()) },
                { float(q.x()), float(q.y()), float(q.z()), float(q.w()) } }));
        }

        void move(Body body, Misc::Vec3d p) { mWorld.move(body, { float(p.x()), float(p.y()), float(p.z()) }); }

        auto cast(const Physics::Query& query) const { return mWorld.cast(query); }
    };

    struct Sample
    {
        int mId = 0;
        float mFraction = 1;
        Vec mNormal;
    };

    void emit(Vec v)
    {
        std::cout << ',' << v.x() << ',' << v.y() << ',' << v.z();
    }

    // Compare geometric queries independently of the movement traces. ID zero means a miss.
    void interactions(bool trace)
    {
        Fixture fixture;
        auto& door = fixture.box(1, { 0, 40, 50 }, { 20, 2, 50 });
        fixture.box(2, { 0, 100, 60 }, { 6, 2, 6 });
        fixture.box(3, { -20, 75, 60 }, { 12, 3, 30 });
        fixture.box(4, { 20, 75, 60 }, { 12, 3, 30 });
        fixture.box(5, { 0, 60, -4 }, { 100, 100, 4 });
        const auto check = [&](std::string_view name, Vec start, Vec end, float radius, int expected) {
            Sample result;
            const Physics::Query query{ { start.x(), start.y(), start.z() }, { end.x(), end.y(), end.z() }, radius };
            if (const auto hit = fixture.cast(query))
                result = { static_cast<int>(hit->mBodyId.value()), hit->mFraction,
                    { hit->mNormal.mX, hit->mNormal.mY, hit->mNormal.mZ } };
            if (result.mId != expected || !(result.mFraction >= 0 && result.mFraction <= 1)
                || (expected && !(std::abs(result.mNormal.length() - 1) < 0.001f)))
                throw std::runtime_error("Unexpected interaction hit: " + std::string(name));
            if (trace)
            {
                std::cout << name << ',' << result.mId << ',' << result.mFraction;
                emit(result.mNormal);
                std::cout << '\n';
            }
        };
        if (trace)
            std::cout << std::setprecision(9) << "scenario,target,fraction,nx,ny,nz\n";
        const Vec eyes(0, 0, 60);
        const Vec behind(0, 120, 60);
        check("activate-door", eyes, behind, 0, 1);
        check("camera-closed", eyes, behind, 6, 1);
        check("projectile-closed", eyes, behind, 1, 1);
        check("zero-length", eyes, eyes, 0, 0);
        check("out-of-reach", eyes, { 0, 30, 60 }, 0, 0);
        fixture.move(door, { 36, 40, 50 });
        check("activate-through-window", eyes, behind, 0, 2);
        check("sight-clear", eyes, { 0, 90, 60 }, 0, 0);
        check("sight-blocked", eyes, { 20, 100, 60 }, 0, 4);
        check("camera-opening", { -2, 0, 60 }, { -2, 120, 60 }, 9, 3);
        check("projectile-opening", eyes, behind, 1, 2);
        check("placement", { 0, 60, 25 }, { 0, 60, -10 }, 0, 5);
        fixture.move(door, { 0, 40, 50 });
        check("closed-again", eyes, behind, 0, 1);
    }

    void replay(const Scenario& scenario, bool trace)
    {
        Fixture fixture;
        const auto name = scenario.mName;
        const bool flying = name == "levitate";
        const bool swimming = name == "swim";
        const float swimLevel = swimming ? 200.f : std::numeric_limits<float>::lowest();
        const bool grounded = !flying && !swimming && name != "fall";
        if (name == "seam")
        {
            fixture.box(1, { 0, -450, -4 }, { 512, 512, 4 });
            fixture.box(2, { 0, 574, -4 }, { 512, 512, 4 });
        }
        else
            fixture.box(1, { 0, 0, -4 }, { 8192, 8192, 4 });
        if (name == "stairs" || name == "descend")
            for (int i = 0; i < 4; ++i)
                fixture.box(2 + i, { 0, 80. + 48 * i, 8. * (i + 1) }, { 80, 24, 8. * (i + 1) });
        if (name == "step" || name == "too-high")
        {
            const double half = name == "step" ? 10 : 20;
            fixture.box(2, { 0, 192, half }, { 100, 128, half });
        }
        if (name == "wall" || name == "corner")
            fixture.box(2, { 50, 100, 80 }, { 4, 260, 80 });
        if (name == "corner")
            fixture.box(3, { 0, 100, 80 }, { 128, 4, 80 }, Fixture::rotation({ 0, 0, 1 }, -0.45));
        if (name == "ceiling")
            fixture.box(2, { 0, 0, 145 }, { 180, 180, 4 });
        if (name == "narrow" || name == "blocked")
        {
            const double offset = name == "narrow" ? 49 : 47;
            for (int side : { -1, 1 })
                fixture.box(side < 0 ? 2 : 3, { side * offset, 80, 80 }, { 32, 4, 80 });
        }
        if (name == "ramp" || name == "steep")
        {
            const double angle = (name == "ramp" ? 30 : 55) * std::numbers::pi / 180;
            fixture.box(2, { 0, 64 + 128 * std::cos(angle), 128 * std::sin(angle) - 4 },
                { 80, 128, 4 }, Fixture::rotation({ 1, 0, 0 }, angle));
        }
        Fixture::Body* platform = nullptr;
        if (name == "platform")
            platform = &fixture.box(2, { 0, 0, 12 }, { 96, 96, 4 });

        Physics::CharacterSettings settings;
        settings.mExtraSteps = true;
        Physics::CharacterMotion actor;
        actor.mIsOnGround = grounded;
        actor.mFlying = flying;
        actor.mSwimLevel = swimLevel;
        const Physics::Cast cast = [&](const Physics::Query& query) {
            return fixture.cast(query);
        };
        const Physics::SweepWorld world(cast, settings, {});
        actor.mPosition = scenario.mStart;
        bool leftFloor = false;
        bool landed = false;
        float apex = actor.mPosition.z();
        for (int tick = 0; tick < scenario.mTicks; ++tick)
        {
            if (platform)
            {
                fixture.move(*platform, { 0, 0, 12. + 0.1 * tick });
            }
            const Vec before = actor.mPosition;
            Vec input = scenario.mInput;
            if (tick && input.z() > 0 && !flying && !swimming)
                input.set(0, 0, 0);
            if (name == "air-control" && tick > 5)
                input.set(60, 0, 0);
            actor.mStandingOn = {};
            const Vec from = before + Vec(0, 0, 60);
            const Vec to = from - Vec(0, 0, 64);
            Sample support;
            int standing = 0;
            if (const auto hit = cast({ { from.x(), from.y(), from.z() }, { to.x(), to.y(), to.z() },
                    settings.mRadius, settings.mHeight, false, true }))
                support = { static_cast<int>(hit->mBodyId.value()), hit->mFraction,
                    { hit->mNormal.mX, hit->mNormal.mY, hit->mNormal.mZ } };
            // This path isolates the shared solver, retaining its slope state across ticks.
            const auto start = Clock::now();
            const auto velocity = Physics::characterVelocity(actor, input, 0, 0);
            Physics::moveCharacter(world, settings, actor, velocity, dt);
            const auto end = Clock::now();
            if (actor.mStandingOn)
                standing = static_cast<int>(fixture.mWorld.placement(actor.mStandingOn));
            if (!std::isfinite(actor.mPosition.length2()) || !std::isfinite(actor.mInertia.length2())
                || !std::isfinite(support.mNormal.length2()) || !(support.mFraction >= 0 && support.mFraction <= 1))
                throw std::runtime_error("Non-finite motion or invalid support sweep");
            leftFloor |= !actor.mIsOnGround;
            landed |= leftFloor && actor.mIsOnGround;
            apex = std::max(apex, actor.mPosition.z());
            if (trace)
            {
                std::cout << name << ',' << tick;
                emit(input);
                emit(actor.mPosition);
                emit((actor.mPosition - before) / dt);
                emit(actor.mInertia);
                std::cout << ',' << actor.mIsOnGround << ',' << actor.mIsOnSlope << ',' << standing << ','
                          << support.mId << ',' << support.mFraction;
                emit(support.mNormal);
                std::cout << ',' << std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count() << '\n';
            }
        }
        if (((name == "jump" || name == "moving-jump" || name == "air-control" || name == "fall") && !landed)
            || (name == "jump" && apex < 40) || (name == "ceiling" && apex > 21.1f)
            || (name == "step" && actor.mPosition.z() < 20) || (name == "too-high" && actor.mPosition.y() >= 64)
            || (name == "narrow" && actor.mPosition.y() < 120) || (name == "blocked" && actor.mPosition.y() >= 80)
            || (name == "wall" && (actor.mPosition.x() > 30.1f || actor.mPosition.y() < 100)))
            throw std::runtime_error("Physics scenario failed: " + std::string(name));
    }


    // Query both named placements after the move. A separate support ray is not
    // the actor's standing identity. Neither observer can affect the next tick.
    void standingSeam(const char* module)
    {
        std::unique_ptr<lua_State, decltype(&lua_close)> state(luaL_newstate(), lua_close);
        auto* lua = state.get();
        if (module)
        {
            std::ifstream file(module);
            if (!file)
                throw std::runtime_error("Cannot open MWScript queries module");
            const std::string source((std::istreambuf_iterator<char>(file)), {});
            luaL_openlibs(lua);
            luaL_sandbox(lua);
            luaL_sandboxthread(lua);
            const auto bytecode = Luau::compile("local register = (function()\n" + source + R"(
end)()
local service = {}
function service:RegisterFunction(name, callback)
    self[name] = callback
end
register(service)
local vector = {}
function vector.__sub(a, b)
    return { Magnitude = math.sqrt((a.X - b.X)^2 + (a.Y - b.Y)^2 + (a.Z - b.Z)^2) }
end
local function at(x, y, z)
    return { Parent = "cell", Position = setmetatable({ X = x, Y = y, Z = z }, vector) }
end
local a, b = at(0, -32, -4), at(0, 32, -4)
return function(x, y, z)
    local player = at(x, y, z)
    local function flag(target)
        return service.GetStandingPC({
            Target = target, Actor = player,
            Resolve = function(_, id)
                assert(id == "player")
                return player
            end,
        })
    end
    return flag(a), flag(b)
end
)");
            if (luau_load(lua, "=standing", bytecode.data(), bytecode.size(), 0) || lua_pcall(lua, 0, 1, 0))
                throw std::runtime_error(lua_tostring(lua, -1));
        }
        std::cout << std::setprecision(9) << "startY,tick,x,y,z,ground,GetStandingPC_A,GetStandingPC_B";
        if (module)
            std::cout << ",v2_A,v2_B";
        std::cout << '\n';
        for (float y : { -32.f, -0.125f, 0.f, 0.125f, 32.f })
        {
            Fixture fixture;
            const auto& a = fixture.box(1, { 0, -32, -4 }, { 64, 32, 4 });
            const auto& b = fixture.box(2, { 0, 32, -4 }, { 64, 32, 4 });
            Physics::CharacterSettings settings;
            settings.mExtraSteps = true;
            Physics::CharacterMotion actor;
            actor.mIsOnGround = true;
            actor.mSwimLevel = std::numeric_limits<float>::lowest();
            const Physics::Cast cast = [&](const Physics::Query& query) { return fixture.cast(query); };
            const Physics::SweepWorld world(cast, settings, {});
            actor.mPosition = { 0, y, 1 };
            for (int tick = 0; tick < 3; ++tick)
            {
                actor.mStandingOn = {};
                Physics::moveCharacter(world, settings, actor, {}, dt);
                const bool onA = actor.mStandingOn == a;
                const bool onB = actor.mStandingOn == b;
                const auto& p = actor.mPosition;
                std::cout << y << ',' << tick << ',' << p.x() << ',' << p.y() << ',' << p.z() << ','
                          << actor.mIsOnGround << ',' << onA << ',' << onB;
                if (module)
                {
                    lua_pushvalue(lua, 1);
                    lua_pushnumber(lua, p.x());
                    lua_pushnumber(lua, p.y());
                    lua_pushnumber(lua, p.z());
                    if (lua_pcall(lua, 3, 2, 0))
                        throw std::runtime_error(lua_tostring(lua, -1));
                    if (!lua_isboolean(lua, -2) || !lua_isboolean(lua, -1))
                        throw std::runtime_error("Missing GetStandingPC flags");
                    std::cout << ',' << lua_toboolean(lua, -2) << ',' << lua_toboolean(lua, -1);
                    lua_pop(lua, 2);
                }
                std::cout << '\n';
                if (!actor.mIsOnGround || onA == onB || (y == -32 && !onA) || (y == 32 && !onB))
                    throw std::runtime_error("Invalid standing placement");
            }
        }
    }
}

static void runScenarios(bool trace)
{
    if (trace)
        std::cout << std::setprecision(std::numeric_limits<float>::max_digits10)
                  << "scenario,tick,ix,iy,iz,x,y,z,vx,vy,vz,inertia_x,inertia_y,inertia_z,ground,slope,"
                     "standing,support,fraction,nx,ny,nz,solver_ns\n";
    const Scenario scenarios[] = {
        { "walk", { 0, 90, 0 } },
        { "run", { 0, 240, 0 } },
        { "strafe", { 90, 0, 0 } },
        { "diagonal", { 64, 64, 0 } },
        { "jump", { 0, 0, 270 } },
        { "moving-jump", { 0, 120, 270 } },
        { "air-control", { 0, 0, 270 } },
        { "fall", {}, { 0, 0, 320 } },
        { "levitate", { 0, 60, 45 }, { 0, 0, 50 } },
        { "swim", { 0, 60, 45 }, { 0, 0, 140 } },
        { "stairs", { 0, 100, 0 } },
        { "descend", { 0, -100, 0 }, { 0, 220, 65 } },
        { "step", { 0, 100, 0 } },
        { "too-high", { 0, 100, 0 } },
        { "wall", { 90, 90, 0 } },
        { "corner", { 90, 90, 0 } },
        { "ceiling", { 0, 0, 270 } },
        { "narrow", { 0, 100, 0 } },
        { "blocked", { 0, 100, 0 } },
        { "seam", { 0, 100, 0 } },
        { "ramp", { 0, 100, 0 } },
        { "steep", { 0, 100, 0 } },
        { "platform", {}, { 0, 0, 17 } },
        { "sustained", { 0, 90, 0 }, { 0, 0, 1 }, 3600 },
    };
    for (const auto& scenario : scenarios)
        replay(scenario, trace);
}

#ifndef NUMIDIUM_SERVER_TEST
int compareJoltCell(const char* config);
int compareJoltProbes(const char* config);
void verifyJoltPrediction();
void traceWorkerStanding();
void verifyJoltQueries();
void verifyJoltRuntime();
void verifyPhysics();
void verifyInterior(const Network::Content::Config& config);
void verifyTerrainParity(const char* config);

int main(int argc, char** argv)
{
    try
    {
        verifyJoltQueries();
        if (argc == 2 && std::string_view(argv[1]) == "--standing-worker")
        {
            traceWorkerStanding();
            return 0;
        }
        if (argc == 3 && std::string_view(argv[1]) == "--standing-v2")
        {
            standingSeam(argv[2]);
            return 0;
        }
        if (argc == 2 && std::string_view(argv[1]) == "--standing")
        {
            standingSeam(nullptr);
            return 0;
        }
        if ((argc == 2 || argc == 3) && std::string_view(argv[1]) == "--physics")
        {
            if (argc == 2)
                verifyPhysics();
            else
                verifyInterior(Network::Content::readConfig(argv[2]));
            return 0;
        }
        if ((argc == 2 || argc == 3) && std::string_view(argv[1]) == "--terrain")
        {
            verifyTerrainParity(argc == 3 ? argv[2] : nullptr);
            return 0;
        }
        if (argc == 2 && std::string_view(argv[1]) == "--runtime")
        {
            verifyJoltRuntime();
            return 0;
        }
        if (argc == 2 && std::string_view(argv[1]) == "--prediction")
        {
            verifyJoltPrediction();
            return 0;
        }
        if ((argc == 2 || argc == 3) && std::string_view(argv[1]) == "--probes")
            return compareJoltProbes(argc == 3 ? argv[2] : nullptr);
        if (argc == 3 && std::string_view(argv[1]) == "--cell")
            return compareJoltCell(argv[2]);
        if (argc == 2 && std::string_view(argv[1]) == "--interactions")
            interactions(true);
        else if (argc == 1)
            runScenarios(true);
        else
            throw std::invalid_argument("Expected no arguments, --interactions, --prediction, --runtime, --physics [CONFIG], --terrain [CONFIG], --probes [CONFIG] or --cell CONFIG");
        return 0;
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}

#else
void verifyPhysicsInteractions()
{
    interactions(true);
}
#endif

void verifyPhysicsParity(bool trace)
{
    interactions(false);
    runScenarios(trace);
}
