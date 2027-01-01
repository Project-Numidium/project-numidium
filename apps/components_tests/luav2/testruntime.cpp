#include <components/luav2/activation.hpp>
#include <components/luav2/bundle.hpp>
#include <components/luav2/content.hpp>
#include <components/luav2/runtime.hpp>
#include <components/luav2/physicsservice.hpp>
#include <components/luav2/signal.hpp>
#include <components/luav2/simulation.hpp>
#include <components/luav2/worldbindings.hpp>
#include <components/obscript/runtime.hpp>
#include <components/sceneutil/viewportprojection.hpp>
#include <components/vfs/filesystemarchive.hpp>
#include <components/vfs/manager.hpp>

#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace
{
    using namespace LuaV2;

    void expectFailure(const auto& function, std::string_view expected)
    {
        try
        {
            function();
        }
        catch (const std::exception& error)
        {
            if (std::string_view(error.what()).find(expected) != std::string_view::npos)
                return;
            throw;
        }
        throw std::runtime_error("Expected error: " + std::string(expected));
    }

    void verifyFailedStart(std::string_view text, std::string_view expected)
    {
        auto bundle = std::make_shared<Bundle>();
        bundle->mSources.push_back({ ScriptKind::Server, "test.v2.lua", std::string(text), "test" });
        Runtime runtime(Role::Server, bundle);
        expectFailure([&] { runtime.start(); }, expected);
        expectFailure([&] { runtime.step(1); }, "inactive");
    }

    struct Counts
    {
        int mFrames = 0;
        int mStops = 0;

        static int increment(lua_State* lua)
        {
            ++*static_cast<int*>(lua_touserdata(lua, lua_upvalueindex(1)));
            return 0;
        }

        void registerService(lua_State* lua)
        {
            lua_pushlightuserdata(lua, &mFrames);
            LuaUtil::Binding::setFunction<increment>(lua, "Frame", 1);
            lua_pushlightuserdata(lua, &mStops);
            LuaUtil::Binding::setFunction<increment>(lua, "Stop", 1);
        }
    };

    void verifyOBScript()
    {
        Runtime runtime(Role::Server, std::make_shared<Bundle>());
        runtime.withState([](lua_State* lua) {
            using namespace LuaUtil::Binding;
            loadText(lua, R"(
                local vm, service, session = ...
                local function word(n)
                    return string.char(n % 256, math.floor(n / 256))
                end
                local function instruction(op, data)
                    return word(op) .. word(#data) .. data
                end
                local function expression(value)
                    return word(#value) .. value
                end
                local header = instruction(0x10, word(16) .. word(0) .. word(0) .. word(1) .. 'r' .. word(1))
                local assign = instruction(0x15, 's' .. word(2) .. expression(' 8 3 /'))
                local code = header .. assign .. instruction(0x11, '')
                local refs = {{Id = 'package'}}
                local menu = instruction(0x10, word(1) .. word(0) .. word(0) .. word(1) .. 'n' .. word(1002) .. word(0))
                local filtered = vm.Decode(menu .. assign .. instruction(0x11, ''), {})[1]
                assert(filtered.Event == session.Event.MenuMode and filtered.Filter == 1002)
                assert(session.Event.OnHit == 8 and session.Event.OnDeath == 10 and session.Event.OnStartCombat == 25)
                local block = vm.Decode(code, refs)[1]
                assert(block.Event == 16 and block.Filter == 'package')
                local context = {Write = function(_, owner, slot, value) owner[slot] = value end}
                local a, b = {}, {}
                block.Run(context, a, refs)
                assert(a[2] == 2 and b[2] == nil)
                assert(not pcall(vm.Decode, code, {}))
                assert(not pcall(vm.Decode, code:sub(1, -2), refs))
                assert(not pcall(vm.Decode, word(0x10) .. word(8000), refs))
                local unknown = instruction(0x16, word(1) .. expression(' X' .. instruction(0x1fff, '')))
                function context:Command() return nil end
                local branch = unknown .. assign .. instruction(0x17, '') .. assign .. instruction(0x19, '')
                vm.Decode(branch, refs)[1].Run(context, b, refs)
                assert(b[2] == nil)
                local warnings = {}
                function context:Warn(text) table.insert(warnings, text) end
                vm.Decode(instruction(0x1fff, word(1) .. '?') .. instruction(0x999, ''), refs)[1].Run(context, b, refs)
                assert(#warnings == 2 and warnings[1]:find('0x1FFF') and warnings[2]:find('0x0999'))
                for _, invalid in {instruction(0x17, ''), instruction(0x18, ''), instruction(0x19, '?'),
                    word(0x1c) .. word(1) .. instruction(0x19, ''), instruction(0x16, word(0) .. expression(' 1'))} do
                    assert(not pcall(vm.Decode(invalid, refs)[1].Run, context, b, refs))
                end
                local calls = 0
                local carrier, listener = {}, {}
                local function handler(owner, args)
                    if calls < 2 then
                        assert(session.Player == (if owner.Id == a.Id then carrier else listener))
                    end
                    assert(owner.Id == a.Id or owner.Id == b.Id)
                    assert(owner.Code == nil and table.isfrozen(owner))
                    assert(#args == 0)
                    calls += 1
                end
                local info = service:GetFunction('gEtAv')
                assert(info.Name == 'GetActorValue' and info.FunctionId == 14 and info.Opcode == 0x100e)
                assert(info.IsCondition and info.IsReference and info.Parameters == 'ActorValue' and table.isfrozen(info))
                assert(service:GetFunction(123).Name == 'PayFine' and service:GetFunction(365).Name == 'GetPlayerInSEWorld')
                assert(service:GetFunction(224).Name == 'GetIsPlayerBirthsign')
                assert(service:GetFunction(197).Name == 'GetPCFactionSteal')
                assert(service:GetFunction(9999) == nil and service:GetFunction('IsChild') == nil)
                assert(not pcall(service.RegisterCommand, service, 'IsChild', handler))
                assert(session.Event.OnActivate == 2 and session.Event.OnAdd == 3 and session.Event.OnEquip == 4)
                assert(session.Event.OnUnequip == 5 and session.Event.OnDrop == 6)
                assert(session.Event.OnActorEquip == 28 and session.Event.OnActorUnequip == 29)
                assert(info.ResultType == 'Number' and service:GetFunction('this').ResultType == 'Reference')
                local warn = session.Warn
                session.Warn = context.Warn
                vm.Decode(instruction(0x1000, word(1) .. '?') .. instruction(0x1fff, ''), refs)[1].Run(session, b, refs)
                assert(warnings[3]:find('unimplemented command MessageBox') and warnings[4]:find('unknown command'))
                session.Warn = warn
                service:RegisterCommand('GetInSameCell', handler)
                assert(not pcall(service.RegisterCommand, service, 0x1020, handler))
                assert(not pcall(service.RegisterCommand, service, 0x100, handler))
                local enumCalls = 0
                for _, op in {0x100e, 0x100f, 0x1013, 0x1046, 0x1083, 0x110e, 0x1115} do
                    service:RegisterCommand(op, function(owner, args)
                        assert(owner.Id == 'test' and #args == 1 and args[1] == 1)
                        enumCalls += 1
                        return 1
                    end)
                    local raw = instruction(op, word(1) .. word(1))
                    vm.Decode(raw, refs)[1].Run(session, {Id = 'test'}, refs)
                end
                assert(enumCalls == 7)
                local refValue = instruction(0x15, 's' .. word(4) .. expression(' Z' .. word(1)))
                vm.Decode(refValue, refs)[1].Run(context, b, {{Id = 'npc', Form = 0x1234}})
                assert(b[4] == 0x1234)
                local storage = {}
                session.Pages = {
                    Get = function(_, scope, _, page, id)
                        assert(scope == 'World' and page == 'OBScript')
                        return storage[id]
                    end,
                    Set = function(_, scope, _, page, id, values)
                        assert(scope == 'World' and page == 'OBScript')
                        storage[id] = values
                    end,
                }
                local tick = instruction(16, word(0) .. word(0) .. word(0))
                    .. instruction(0x16, word(0) .. expression(' 0')) .. instruction(0x1020, '')
                    .. instruction(0x19, '') .. instruction(0x19, '')
                    .. instruction(0x1020, '') .. instruction(17, '')
                local script = {RecordId = 'sample', Variables = {{Name = 'Temp', Index = 2}},
                    Programs = {{Bytecode = code .. tick, Count = 1, Offset = 0, Stage = -1}}, Operands = refs}
                session.Records = {GetRecord = function() return script end}
                a.Id, b.Id = 'first', 'second'
                for _, owner in {a, a, b} do
                    session:Attach(owner, {ScriptId = 'sample'})
                end
                service:RegisterCommand(0x104a, function(owner, args)
                    assert(owner.Id == 'first' and args[1].Id == 'package')
                    return 7
                end)
                local global = instruction(0x15, 's' .. word(3) .. expression(' G' .. word(1) .. ' ~'))
                vm.Decode(global, refs)[1].Run(session, a, refs)
                assert(session:Read(a, 3) == -7)
                a.PlayerContext = carrier
                session:Step(0.1, listener)
                assert(calls == 2 and a.Slots.temp == 2 and session.Player == listener)
                session:Dispatch(a, session.Event.OnPackageDone, 'wrong')
                assert(session:Read(a, 2) == 0)
                session:Dispatch(a, session.Event.OnPackageDone, 'package')
                assert(storage.first['2'] == 2 and session:Read(b, 2) == 0)
                session.Dialogue = {}
                session:Write(a, 2, 0)
                assert(session:Read(a, 2) == 0)
                session.Dialogue = nil
                assert(session:Read(a, 2) == 2)
                a.Interval, b.Suspended = 0.25, true
                session:Step(0.125, {})
                assert(calls == 2)
                session:Step(0.125, {})
                assert(calls == 3 and session.Delta == 0.125)
                b.Suspended = false
                session:Step(0.125, {})
                assert(calls == 4)
                session:Warn('test warning', script)
                session:Warn('test warning', script)
                local count = 0
                local recovered = false
                for message in session.Warnings do
                    count += 1
                    if message:find('ignoring endif without matching if') then recovered = true end
                end
                assert(count == 2 and recovered)
            )", "obscript-test");
            OBScript::pushDecoder(lua);
            lua_newtable(lua);
            OBScript::registerService(lua);
            OBScript::pushContext(lua);
            call(lua, 3, 0);
        });
    }

    void verifyProjection()
    {
        const glm::dvec3 eye(3210, -9500, 72);
        const glm::dvec3 forward(0, 1, 0);
        const auto view = SceneUtil::viewMatrix({ { 3210, -9500, 72 }, { 0, 1, 0 }, { 0, 0, 1 } });
        const auto projection = SceneUtil::projectionMatrix({ 90, 4, 1000, 1280, 640, {} });
        const auto near = SceneUtil::worldPointFromViewport(view, projection, 0.5, 0.5);
        if (!near || glm::length(*near - eye - forward * 4.0) > 1e-7)
            throw std::runtime_error("Expected the centre of the near plane");
        const auto corner = SceneUtil::worldPointFromViewport(view, projection, 1, 0, 200);
        if (!corner || glm::length(*corner - eye - glm::dvec3(400, 200, 200)) > 1e-7)
            throw std::runtime_error("Viewport depth must be measured along the camera axis");
        const auto pixel = SceneUtil::viewportPointFromWorld(view, projection, *corner);
        if (!pixel || glm::length(*pixel - glm::dvec2(1, 0)) > 1e-7)
            throw std::runtime_error("Viewport round trip failed");
        if (SceneUtil::viewportPointFromWorld(view, projection, eye - forward)
            || SceneUtil::viewportPointFromWorld(view, projection, eye + forward)
            || SceneUtil::viewportPointFromWorld(view, projection, eye + forward * 1100.0)
            || SceneUtil::viewportPointFromWorld(view, projection, *corner + glm::dvec3(1, 0, 0))
            || SceneUtil::worldPointFromViewport(view, projection, -0.1, 0.5)
            || SceneUtil::worldPointFromViewport(view, projection, 0.5, 0.5, 0))
            throw std::runtime_error("Expected offscreen and invalid coordinates to be rejected");
    }

    void verifyMathTypes()
    {
        const char* checks = R"(
            local Vector2 = Numidium.Vector2
            local Vector3 = Numidium.Vector3
            local Quaternion = Numidium.Quaternion
            local Transform = Numidium.Transform
            local function near(a, b)
                assert((a - b).Magnitude < 1e-8, tostring(a) .. " ~= " .. tostring(b))
            end

            local v = Vector2.new(3, 4)
            assert(typeof(v) == 'Vector2' and v.Magnitude == 5 and v:Dot(v) == 25)
            assert(v:Cross(Vector2.new(4, 3)) == -7)
            assert(v.Unit == v / 5 and Vector2.Zero.Unit == Vector2.Zero)
            local x = Vector3.new(1, 0, 0)
            local y = Vector3.new(0, 1, 0)
            local z = Vector3.new(0, 0, 1)
            assert(x:Cross(y) == z and y:Dot(z) == 0)
            assert(x + y + z == Vector3.One and -(2 * x) == x * -2)
            assert(x:Lerp(y, 0.5) == (x + y) / 2)
            assert(Vector3.new(2, 4, 6) / Vector3.new(1, 2, 3) == Vector3.One * 2)
            assert(Vector3.Zero.Unit == Vector3.Zero and table.isfrozen(Vector3))
            assert(not pcall(function() x.X = 2 end))
            assert(not pcall(function() return x + v end))
            assert(not pcall(function() return v / 0 end))
            assert(not pcall(Vector3.new, 0, math.huge, 1))
            assert(not pcall(Quaternion.new, 0, 0, 0, 0))
            assert(not pcall(Quaternion.FromAxisAngle, Vector3.Zero, 1))

            local Ray = Numidium.Ray
            local ray = Ray.new(x, y * 10)
            assert(typeof(ray) == "Ray" and ray.Origin == x and ray.Direction == y and ray.Length == 10)
            assert(ray.Destination == x + y * 10 and ray == Ray.new(x, y, 10))
            assert(not pcall(function() ray.Length = 0 end))
            assert(not pcall(Ray.new, x, Vector3.Zero))
            assert(not pcall(Ray.new, x, y, -1))
            assert(not pcall(Ray.new, x, y, math.huge))

            local turn = math.pi / 2
            local yaw = Quaternion.FromEulerAngles(0, 0, turn)
            assert(typeof(yaw) == 'Quaternion' and Quaternion.new(0, 0, 0, 2) == Quaternion.Identity)
            near(yaw * y, x)
            near(yaw:Inverse() * x, y)
            near(Quaternion.FromAxisAngle(z, turn):RotateVector(y), x)
            near(Quaternion.Identity:Slerp(yaw, 0.5) * y, (x + y).Unit)
            local rotation = Quaternion.FromEulerAngles(0.2, 0.3, 0.4)
            near(rotation:ToEulerAngles(), Vector3.new(0.2, 0.3, 0.4))
            local pitch = Quaternion.FromAxisAngle(x, turn)
            near(Quaternion.FromEulerAngles(turn, 0, turn) * x, z)
            near((pitch * yaw) * x, z)

            local origin = Vector3.new(20, 8, 10)
            local parent = Transform.new(origin, yaw)
            assert(typeof(parent) == 'Transform')
            near(parent.ForwardVector, x)
            near(parent.RightVector, -y)
            near(parent.UpVector, z)
            near(parent * y, origin + x)
            near(parent:PointToObjectSpace(parent:PointToWorldSpace(z)), z)
            near(parent:VectorToObjectSpace(parent:VectorToWorldSpace(x)), x)
            near(parent:Inverse() * (parent * x), x)
            local child = Transform.new(y, rotation)
            local world = parent * child
            near(world * x, parent * (child * x))
            near(parent:ToObjectSpace(world).Position, child.Position)
            near(parent:ToObjectSpace(world).ForwardVector, child.ForwardVector)
            near(parent:ToWorldSpace(child).Position, world.Position)
            near(Transform.Identity:Lerp(parent, 0.5).Position, origin / 2)
            assert(Transform.new(Vector3.Zero) == Transform.Identity)
            assert(not pcall(function() parent.Rotation = yaw end))
            assert(not pcall(function() yaw.Z = 1 end))
        )";
        auto bundle = std::make_shared<Bundle>();
        bundle->mSources = { { ScriptKind::Client, "client.v2.lua", checks, "test" },
            { ScriptKind::Server, "server.v2.lua", checks, "test" } };
        for (const auto role : { Role::Client, Role::Server })
        {
            Runtime runtime(role, bundle);
            runtime.start();
        }
    }

    void verifyRoles()
    {
        auto bundle = std::make_shared<Bundle>();
        bundle->mContentNames = { "example.esm" };
        bundle->mSources = {
            { ScriptKind::Shared, "scripts/shared.lua", "return {}", "common" },
            { ScriptKind::ClientModule, "scripts/view.lua", "return 'client module'", "app" },
            { ScriptKind::ServerModule, "scripts/rules.lua", "return 'server module'", "app" },
            { ScriptKind::ClientModule, "scripts/private.lua", "return 1", "another" },
            { ScriptKind::Client, "client.v2.lua", R"(
                local services = Numidium.Services
                local run = services.RunService
                local state = require('scripts.shared')

                assert(services.MultiplayerService == nil and services.RulesService == nil)
                assert(run.Role == 'Client' and run.Heartbeat == nil and run.PreRender == Numidium.Events.OnFrame)
                assert(services.ContentService.HasFile('EXAMPLE.esm'))
                assert(services.ContentService.GetGameId() == 'master:example.esm')
                assert(state.started == nil and require('scripts.shared') == state)
                state.started = true

                assert(not pcall(require, 'scripts.private'))
                assert(not pcall(require, 'scripts.rules'))
                assert(not pcall(rawset, services.ViewService, 'Frame', false))
                assert(not pcall(function() Numidium = nil end))
                run.PreRender:Connect(function(dt)
                    assert(dt == 0.25 and require('scripts.view') == 'client module')
                    services.ViewService.Frame()
                end)
                run.Stopping:Connect(services.ViewService.Stop)
            )",
                "app" },
            { ScriptKind::Server, "server.v2.lua", R"(
                local services = Numidium.Services
                local run = services.RunService
                local state = require('scripts.shared')

                assert(services.MultiplayerService == nil and services.ViewService == nil)
                assert(run.Role == 'Server' and run.PreRender == nil)
                assert(Numidium.UI == nil and Numidium.Events == nil and services.UserInputService == nil)
                assert(state.started == nil and require('scripts.rules') == 'server module')
                assert(not pcall(require, 'scripts.view'))
                state.started = true

                local connection
                connection = run.Heartbeat:Connect(function(dt)
                    assert(dt == 0.05)
                    connection:Disconnect()
                    services.RulesService.Frame()
                end)
                run.Stopping:Connect(services.RulesService.Stop)
            )",
                "app" },
        };

        Counts client;
        Counts server;
        {
            Runtime application(Role::Client, bundle);
            application.registerService(
                Role::Client, "ViewService", [&](lua_State* lua) { client.registerService(lua); });
            application.registerService(
                Role::Server, "RulesService", [](lua_State*) { throw std::logic_error("role"); });
            expectFailure([&] { application.registerService(Role::Client, "RunService", {}); }, "Duplicate");
            expectFailure([&] { application.step(0); }, "inactive");
            application.start();
            expectFailure([&] { application.start(); }, "already started");
            expectFailure([&] { application.registerService(Role::Client, "Late", {}); }, "after startup");

            for (int i = 0; i < 2; ++i)
            {
                Runtime world(Role::Server, bundle);
                world.registerService(
                    Role::Server, "RulesService", [&](lua_State* lua) { server.registerService(lua); });
                world.start();
                world.step(0.05);
                world.step(0.05);
                application.step(0.25);
            }
            if (server.mStops != 2 || client.mStops != 0)
                throw std::runtime_error("World and application shutdown overlapped");
        }
        if (client.mFrames != 2 || server.mFrames != 2 || client.mStops != 1)
            throw std::runtime_error("Unexpected runtime callback counts");
    }

    void verifyApplicationScopes()
    {
        auto bundle = std::make_shared<Bundle>();
        bundle->mSources = { { ScriptKind::ClientModule, "view.lua", "return {}", "app" },
            { ScriptKind::Client, "menu.v2.lua", R"(
                local view = require('view')
                assert(view == require('view') and view.started == nil)
                view.started = true
                assert(Numidium.Application and Numidium.Services == nil)
            )",
                "app" } };
        Runtime application(Role::Client, std::make_shared<Bundle>());
        application.start();
        lua_State* client = nullptr;
        application.withState([&](lua_State* lua) {
            client = lua;
            expectFailure([&] { application.withState([](lua_State*) {}); }, "re-enter");
        });

        for (int i = 0; i < 2; ++i)
        {
            Runtime menu(application, bundle);
            menu.startEntry(bundle->mSources.back(), [&](lua_State* lua, int require) {
                if (client != lua || !lua_isfunction(lua, require))
                    throw std::runtime_error("Menu started outside the application VM");
                lua_newtable(lua);
                lua_pushboolean(lua, true);
                lua_setfield(lua, -2, "Application");
            });
            expectFailure([&] { menu.start(); }, "already started");
        }
    }

    void verifyActorQueries()
    {
        auto world = std::make_shared<World>();
        world->mPhysicsCell = "cell:Test";
        world->put({ .mId = "cell:Test", .mKind = Kind::Cell });
        const auto add = [&](const char* id, float y, const char* cell = "cell:Test") {
            return world->put({ .mId = id, .mKind = Kind::NPC, .mParent = cell, .mPosition = { 0, y, 0 } });
        };
        add("caster", 0);
        add("other", 20, "cell:Another");
        add("private", 40);
        world->mReplication.mPolicies["private"].mInstance = "another quest";
        world->setAttribute(add("gone", 50), "Disabled", true, true);
        world->setAttribute(add("dead", 55), "Dead", true, true);
        add("near", 80);
        add("far", 150);
        world->put({ .mId = "3", .mKind = Kind::Door, .mParent = "cell:Test" });
        world->mCast = [](const Physics::Query& query) -> std::optional<Physics::Hit> {
            if ((query.mFilter && !(*query.mFilter)(3)) || query.mTo.mY < 120)
                return {};
            return Physics::Hit{ { 0, 120, 60 }, { 0, -1, 0 }, 0.6f, 3 };
        };
        world->mCellCasts[world->mPhysicsCell] = world->mCast;
        auto scripts = std::make_shared<Bundle>();
        scripts->mSources.push_back({ ScriptKind::Server, "queries.v2.lua", R"(
            local world = Numidium.Services.WorldService
            local actor = world:GetObjectById("caster")
            local physics = actor.Parent.Physics
            local near = world:GetObjectById("near")
            local far = world:GetObjectById("far")
            local door = world:GetObjectById("3")
            local options = { Observer = actor, Exclude = { actor }, IgnoreActors = false }
            local from = Numidium.Vector3.new(0, 0, 60)
            local to = Numidium.Vector3.new(0, 200, 60)
            local ray = Numidium.Ray.new(from, to - from)
            assert(physics:Raycast(ray).Object == door)
            local hit = physics:Raycast(ray, options)
            assert(hit.Object == near and math.abs(hit.Distance - 64) < 0.1 and hit.Normal.Y < -0.99)
            assert(physics:Spherecast(from, to, 5, options).Object == near)
            local sweep = physics:Capsulecast(from, to, 5, 40, options)
            assert(sweep.Object == near and math.abs(sweep.Distance - 59) < 0.1)
            assert(physics:OverlapsCapsule(Numidium.Vector3.new(0, 80, 60), 5, 40, options))
            options.Exclude = { actor, near }
            assert(physics:Raycast(ray, options).Object == door)
            options.Include = { far, near }
            assert(physics:Raycast(ray, options).Object == far)
            options.Include = {}
            assert(not physics:Raycast(ray, options))
        )", "test" });
        Runtime runtime(Role::Server, scripts);
        auto& view = runtime.bindWorld(world, {});
        registerPhysicsService(runtime, Role::Server, view);
        runtime.start();
    }

    void verifyRenderTime()
    {
        auto scripts = std::make_shared<Bundle>();
        scripts->mSources.push_back({ ScriptKind::Client, "renderclock.v2.lua", R"(
            local clock = Numidium.Services.TimeService
            local sample = clock:GetTime()
            local time = clock:GetRenderTime()
            assert(sample.Day == 16 and sample.Hour == 23.5)
            if sample.SimulationSeconds == 0 then
                assert(time.SimulationSeconds == 0 and time.Hour == 23.5 and time.DaysPassed == 1)
            else
                assert(time.SimulationSeconds == 4.25 and time.Hour == 0.5)
                assert(time.Day == 17 and time.Month == 8 and time.DaysPassed == 2)
            end
            assert(clock:GetTime().Hour == 23.5)
        )", "test" });
        for (bool attached : { false, true })
        {
            auto world = std::make_shared<World>(false);
            world->put({ .mId = "simulation", .mKind = Kind::Object,
                .mAttributes = { { "Elapsed", 14.5 * 3600 }, { "Seconds", attached ? 4. : 0. } } });
            if (attached)
                world->mRenderTime = World::RenderTime{ 48.5 * 3600, 4.25 };
            Runtime runtime(Role::Client, scripts);
            auto& view = runtime.bindWorld(world, {});
            registerSimulation(runtime, view, Role::Client, false);
            runtime.start();
        }
    }

    void verifyClientRays()
    {
        auto world = std::make_shared<World>(false);
        world->put({ .mId = "actor:42", .mKind = Kind::NPC });
        world->mCast = [](const Physics::Query&) { return std::nullopt; };
        world->mClientRaycast = [](const Physics::Query& query, bool ignoreActors, const ObjectFilter& filter) -> std::optional<ClientHit> {
            if (!query.mVisual || ignoreActors || query.mTo.mX != 20 || (filter && !filter("actor:42")))
                return {};
            return ClientHit{ { { 5, 0, 0 }, { -1, 0, 0 }, 0.25f }, "actor:42" };
        };
        auto scripts = std::make_shared<Bundle>();
        scripts->mSources.push_back({ ScriptKind::Client, "rays.v2.lua", R"(
            local physics = Numidium.Services.PhysicsService
            local ray = Numidium.Ray.new(Numidium.Vector3.Zero, Numidium.Vector3.new(1, 0, 0), 20)
            assert(not physics:Raycast(ray))
            assert(not physics:Raycast(ray, { Visual = true }))
            local hit = assert(physics:Raycast(ray, { Visual = true, IgnoreActors = false }))
            assert(hit.Distance == 5 and hit.Fraction == 0.25 and hit.Position.X == 5)
            assert(hit.Object and hit.Object == Numidium.Services.WorldService:GetObjectById("actor:42"))
            assert(hit.Normal:Dot(ray.Direction) == -1)
            assert(not physics:Raycast(ray, { Visual = true, IgnoreActors = false, Exclude = { hit.Object } }))
        )", "test" });
        Runtime runtime(Role::Client, scripts);
        auto& view = runtime.bindWorld(world, {});
        registerPhysicsService(runtime, Role::Client, view);
        runtime.start();
    }

    void verifyObjectLifetimes()
    {
        auto world = std::make_shared<World>();
        const ObjectState initial{ .mId = "ref", .mKind = Kind::Door, .mParent = "cell" };
        world->put(initial);
        world->put({ .mId = "cell", .mKind = Kind::Cell });
        world->put({ .mId = "barrel", .mKind = Kind::Container, .mParent = "cell" });
        world->put({ .mId = "book", .mKind = Kind::Book, .mParent = "cell" });
        world->setDoorWriter([&](ObjectState state, bool open) {
            state.mOpen = open;
            world->put(std::move(state));
        });
        auto scripts = std::make_shared<Bundle>();
        scripts->mSources.push_back({ ScriptKind::Server, "objects.v2.lua", R"(
            local world = Numidium.Services.WorldService
            local door = world:GetObjectById("ref")
            local count = Numidium.Services.Count
            local changed = door:GetPropertyChangedSignal("IsOpen")
            local book = world:GetObjectById("book")
            local barrel = world:GetObjectById("barrel")

            book:GetPropertyChangedSignal("Parent"):Connect(function()
                assert(book.Parent == barrel and barrel:GetChildren()[1] == book)
                assert(book:IsA("Item") and book.Parent.Parent == world:GetCell("cell"))
                count.Frame()
            end)

            changed:Connect(function()
                assert(door.IsOpen)
                count.Frame()
            end)
            door.IsOpen = true
            door.IsOpen = true
            assert(door.IsOpen and typeof(door.Position) == "Vector3")
            assert(door.Transform.Position == door.Position and door.Transform.Rotation == door.Rotation)
            assert(door.Rotation == Numidium.Quaternion.Identity)
            assert(not pcall(function() door.Position.X = 1 end))
            assert(not pcall(function() door.Transform = Numidium.Transform.Identity end))
            assert(not pcall(function()
                door:SetAttribute("invalid", math.huge)
            end))

            world.ObjectRemoved:Connect(function(object)
                assert(object == door and object.Id == "ref" and not object.IsValid)
                assert(not pcall(function()
                    return object.Name
                end))
                assert(not pcall(function()
                    object.IsOpen = false
                end))
                count.Stop()
            end)
            world.ObjectAdded:Connect(function(object)
                assert(object ~= door and object.IsValid and object.Id == door.Id)
                assert(not pcall(function()
                    changed:Connect(function() end)
                end))
                count.Frame()
            end)
        )",
            "test" });
        Counts counts;
        Runtime runtime(Role::Server, scripts);
        runtime.bindWorld(world, {});
        runtime.registerService(Role::Server, "Count", [&](lua_State* lua) { counts.registerService(lua); });
        runtime.start();
        runtime.step(1);
        if (counts.mFrames != 1 || !world->find("ref")->mState.mOpen)
            throw std::runtime_error("A direct write must produce exactly one door change");
        world->put({ .mId = "book", .mKind = Kind::Book, .mParent = "barrel" });
        world->remove("ref");
        world->put(initial);
        runtime.step(1);
        if (counts.mFrames != 3 || counts.mStops != 1)
            throw std::runtime_error("Object identity survived a lifetime change");
    }

    void verifyContent()
    {
        for (const auto role : { Role::Client, Role::Server })
        {
            Runtime runtime(role, std::make_shared<Bundle>());
            runtime.withState([](lua_State* lua) {
                using namespace LuaUtil::Binding;
                lua_newtable(lua);
                lua_pushliteral(lua, "Overridden");
                lua_setfield(lua, -2, "scompanionshare");
                lua_pushliteral(lua, "Sneak skill");
                lua_setfield(lua, -2, "sskillsneak");
                prepareTes3Content(lua);
                loadText(lua, R"(
                    local drafts = ...
                    assert(table.isfrozen(drafts) and table.isfrozen(drafts.skills.Sneak))
                    assert(drafts.gameSettings.sCompanionShare == nil)
                    assert(drafts.gameSettings.fDifficultyMult == 5)
                    assert(drafts.skills.Sneak.name == 'Sneak skill')
                    assert(drafts.attributes.Strength.name == 'sAttributeStrength')
                    assert(drafts.doors.prisonmarker and drafts.statics.doormarker)
                    assert(drafts.weathers.Ashstorm.scriptId == 6)
                    assert(drafts.weathers.Blizzard.stormParticleRotation)
                    assert(next(drafts.magicEffects))
                )",
                    "verify-content");
                lua_insert(lua, -2);
                call(lua, 1, 0);
            });
            runtime.start();
        }
    }

    void verifyTravelSounds(const std::filesystem::path& scripts)
    {
        auto bundle = std::make_shared<Bundle>();
        bundle->mSources = {
            { ScriptKind::ClientModule, "sounds.lua", readSource(scripts / "activation_sounds.lua"), "test" },
            { ScriptKind::Client, "travel.v2.lua", R"(
                require('sounds').Mount()
                local activation = Numidium.Services.ActivationService
                assert(activation:Request('42', Numidium.Vector3.new(1, 2, 3)))
                assert(not activation:Request('43'))
                activation.Resolved:Connect(function(result)
                    assert(result.TargetId == '42' and result.Result == 'Rejected' and result.Reason == 'Locked')
                    assert(activation:Request('43'))
                end)
            )",
                "test" },
        };

        auto world = std::make_shared<World>(false);
        world->put({ .mId = "actor:1", .mKind = Kind::Actor });
        world->addPlayer("player:1", "character", "actor:1", "Traveller");
        world->put({ .mId = "record:hatch", .mKind = Kind::Record,
            .mAttributes = { { "OpenSoundId", std::string("Hatch Open") } } });
        const auto hatch = world->put({ .mId = "door", .mKind = Kind::Door, .mRecord = "record:hatch" });

        int localSounds = 0;
        int spatialSounds = 0;
        Runtime client(Role::Client, bundle);
        auto& view = client.bindWorld(world, "player:1");
        ActivationService::registerClient(client, view);
        client.registerService(Role::Client, "SoundService", [&](lua_State* lua) {
            lua_pushlightuserdata(lua, &localSounds);
            LuaUtil::Binding::setFunction<Counts::increment>(lua, "playSound", 1);
            lua_pushlightuserdata(lua, &spatialSounds);
            LuaUtil::Binding::setFunction<Counts::increment>(lua, "PlaySoundAt", 1);
        });
        client.start();
        const auto intent = std::exchange(world->mRequestedActivation, std::nullopt);
        if (!intent || intent->mTarget != "42" || intent->mHit != Physics::Point{ 1, 2, 3 })
            throw std::runtime_error("Activation lost the initial target or focus");
        world->activationResolved("42", ActivationDecision::Reject, ActivationFailure::Locked);
        if (!world->mRequestedActivation || world->mRequestedActivation->mTarget != "43"
            || world->mRequestedActivation->mHit)
            throw std::runtime_error("Activation resolution or target-only request failed");
        world->travelStarting(hatch);
        if (localSounds != 1 || spatialSounds != 0)
            throw std::runtime_error("The traveller must hear the door immediately, without a frame step");
        world->activated(hatch->mState, "actor:1", "Travel", {});
        world->activated(hatch->mState, "actor:2", "Travel", {});
        client.dispatchWorldEvents();
        if (localSounds != 1 || spatialSounds != 1)
            throw std::runtime_error("Travel replayed the local sound or lost the observer's spatial sound");
        world->deliver({ "Numidium.Sound3D", { EventObject{ "door" }, std::string("Open Lock"), 1.0, 1.0 } });
        client.dispatchWorldEvents();
        client.dispatchWorldEvents();
        if (localSounds != 1 || spatialSounds != 2)
            throw std::runtime_error("Expected one spatial MWScript sound at the door");
    }

    void verifyTooltips(const std::filesystem::path& scripts, const std::filesystem::path& tests)
    {
        auto bundle = std::make_shared<Bundle>();
        bundle->mContentNames = { "Morrowind.esm" };
        bundle->mSources = {
            { ScriptKind::Client, "hierarchy.v2.lua", R"(
                local actor = Numidium.Services.PlayerService.LocalPlayer.Actor
                assert(actor:IsA('MorrowindActor') and actor:IsA('Actor') and not actor:IsA('OblivionActor'))
                assert(actor.Life == nil and actor.FactionRanks.guild == 2 and actor.Morrowind.FactionRanks.guild == 2)
                local door = Numidium.Services.WorldService:GetObjectById('door')
                assert(door:IsA('MorrowindDoor') and door:IsA('Door') and not door:IsA('OblivionDoor'))
            )", "test" },
            { ScriptKind::ClientModule, "tooltip_services.lua", readSource(tests / "tooltip_services.lua"), "test" },
            { ScriptKind::Client, "tooltips.v2.lua", readSource(tests / "tooltips.v2.lua"), "test" },
        };
        const std::string services = "local Numidium = require('tooltip_services')\n";
        for (const std::string path : { "magic_rules.lua", "item_properties.lua", "ownership.lua",
                 "ui/spell_effect.lua", "cell_names.lua", "ui/tooltips/debug.lua", "ui/tooltips/description.lua",
                 "ui/inventory/feedback.lua", "ui/tooltips/item.lua", "ui/tooltips/magic.lua", "ui/tooltips/view.lua",
                 "ui/tooltips/world.lua", "ui/constants.lua", "ui/components/font_color.lua", "ui/components/image.lua",
                 "ui/components/stat_bar.lua", "ui/components/label.lua", "ui/components/message_box.lua",
                 "ui/components/tooltip.lua" })
        {
            bundle->mSources.push_back({ ScriptKind::ClientModule, "scripts/numidium-v2/morrowind/" + path,
                services + readSource(scripts / path), "test" });
        }
        bundle->mSources.push_back({ ScriptKind::ClientModule, "scripts/numidium-v2/ui/layout.lua",
            services + readSource(scripts.parent_path() / "ui/layout.lua"), "test" });
        for (const std::string name : { "box", "textures" })
            bundle->mSources.push_back({ ScriptKind::ClientModule,
                "scripts/numidium-v2/morrowind/ui/components/" + name + ".lua", services + "return Numidium.UI", "test" });

        auto replica = std::make_shared<World>(false);
        auto actor = replica->put({ .mId = "actor:1", .mKind = Kind::Actor, .mMorrowind = MorrowindActor{} });
        replica->addPlayer("player:1", "character", actor->mState.mId, "Reader");
        auto player = replica->find("player:1");
        player->mState.mViewerData["FactionRanks"]["guild"] = 2.;
        player->mState.mViewerData["Expelled"]["outcast"] = true;
        const auto door = replica->put({ .mId = "door", .mKind = Kind::Door,
            .mAttributes = { { "Locked", true }, { "LockLevel", 100. }, { "Faction", std::string("guild") },
                { "OwnerRank", 2. }, { "OwnerGlobal", std::string("released") } } });
        door->mState.mViewerData["Globals"]["released"] = 1.;

        int changes = 0;
        Runtime runtime(Role::Client, bundle);
        auto& view = runtime.bindWorld(replica, player->mState.mId);
        runtime.registerService(Role::Client, "FocusTest", [&](lua_State* lua) {
            view.mFocusChanged.push(lua);
            lua_setfield(lua, -2, "FocusChanged");
            lua_pushlightuserdata(lua, &changes);
            LuaUtil::Binding::setFunction<Counts::increment>(lua, "Changed", 1);
        });
        runtime.start();
        view.setFocus(door);
        view.setFocus(door);
        auto unlocked = door->mState;
        unlocked.mAttributes["Locked"] = false;
        replica->apply(unlocked, false);
        runtime.dispatchWorldEvents();
        view.setFocus(nullptr);
        if (changes != 3)
            throw std::runtime_error("Expected focus, lock change and focus loss exactly once each");
    }

    void verifyControls(const std::filesystem::path& scripts, const std::filesystem::path& tests)
    {
        auto bundle = std::make_shared<Bundle>();
        // Supply the same deterministic device state to both production controllers.
        const std::string services = "local Numidium = require('devices')\n";
        bundle->mSources = {
            { ScriptKind::ClientModule, "devices.lua", readSource(tests / "devices.lua"), "test" },
            { ScriptKind::ClientModule, "flight.lua",
                "local service = {}\nlocal function setup(...)\n" + readSource(scripts.parent_path() / "projectiles.lua")
                    + "\nend\nsetup(service, Numidium.Vector3)\nreturn service",
                "test" },
            { ScriptKind::ClientModule, "projectile_visuals.lua",
                "local Numidium = require('projectile_devices')\n" + readSource(scripts / "projectile_visuals.lua"), "test" },
            { ScriptKind::ClientModule, "projectile_devices.lua", readSource(tests / "projectile_devices.lua"), "test" },
            { ScriptKind::Client, "projectiles.v2.lua", readSource(tests / "projectiles.v2.lua"), "test" },
            { ScriptKind::ClientModule, "camera.lua", services + readSource(scripts / "camera.lua"), "test" },
            { ScriptKind::ClientModule, "player_controls.lua", services + readSource(scripts / "player_controls.lua"), "test" },
            { ScriptKind::ClientModule, "animation_controller.lua",
                services + readSource(scripts / "animation_controller.lua"), "test" },
            { ScriptKind::ClientModule, "equipment.lua", readSource(scripts / "equipment.lua"), "test" },
            { ScriptKind::ClientModule, "scripts/numidium-v2/morrowind/magic_visuals.lua",
                services + readSource(scripts / "magic_visuals.lua"), "test" },
            { ScriptKind::ClientModule, "scripts/numidium-v2/morrowind/item_sounds.lua",
                "return {GetPickupSound = function() end}", "test" },
            { ScriptKind::Client, "controls.v2.lua", readSource(tests / "controls.v2.lua"), "test" },
            { ScriptKind::Client, "ammunition.v2.lua", readSource(tests / "ammunition.v2.lua"), "test" },
        };
        Runtime runtime(Role::Client, bundle);
        runtime.start();
    }

    void verifyVirtualFiles()
    {
        const std::filesystem::path root = "runtime-fixtures";
        std::filesystem::create_directories(root);
        std::ofstream(root / "app.v2.lua") << "assert(require('view') == 42)";
        std::ofstream(root / "view.lua") << "return 42";
        VFS::Manager vfs;
        vfs.addArchive(std::make_unique<VFS::FileSystemArchive>(root, std::vector<std::string>{}));
        vfs.buildIndex();

        auto bundle = std::make_shared<Bundle>();
        addDeclarations(*bundle, vfs, "app.nscripts",
            "MENU: menu.lua\nCLIENT: app.v2.lua\nCLIENT_MODULE: view.lua\nSERVER: absent.v2.lua\n",
            SourceSet::ClientOnly);
        if (bundle->mSources.size() != 2 || bundle->hasEntry(Role::Server))
            throw std::runtime_error("Unexpected VFS source set");
        Runtime runtime(Role::Client, bundle);
        runtime.start();
    }
}

int main(int argc, char** argv)
{
    try
    {
        if (argc == 4 && std::string_view(argv[1]) == "--tooltips")
        {
            verifyTooltips(argv[2], argv[3]);
            return 0;
        }
        if (argc == 4 && std::string_view(argv[1]) == "--controls")
        {
            verifyControls(argv[2], argv[3]);
            verifyTravelSounds(argv[2]);
            return 0;
        }
        verifyOBScript();
        verifyProjection();
        verifyMathTypes();
        verifyRoles();
        verifyApplicationScopes();
        verifyActorQueries();
        verifyRenderTime();
        verifyClientRays();
        verifyObjectLifetimes();
        verifyContent();
        verifyVirtualFiles();
        verifyFailedStart("error('startup failed')", "startup failed");
        verifyFailedStart("while true do end", "instruction limit");
        verifyFailedStart("local b = buffer.create(64000000)", "memory");
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
