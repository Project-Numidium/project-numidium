#ifndef NUMIDIUM_COMPONENTS_LUAV2_MOVEMENT_H
#define NUMIDIUM_COMPONENTS_LUAV2_MOVEMENT_H

#include "movementtypes.hpp"

#include <components/lua/binding.hpp>
#include <components/physics/character.hpp>
#include <components/physics/query.hpp>

#include <optional>
#include <utility>
#include <vector>

namespace LuaV2
{
    class Runtime;
    class World;
    struct ObjectState;

    // Feet Z below which a Morrowind actor swims. Uses the rendered height, never the camera.
    std::optional<float> swimLevel(const World& world, const ObjectState& actor, float height);
    float descentScale(const ObjectState& actor);

    Movement readMovementRequest(lua_State* lua);

    class MovementService
    {
    public:
        void registerClient(Runtime& runtime);
        std::optional<Movement> takeRequest();
        void registerServer(Runtime& runtime, World& world);
        void loadRules(lua_State* lua, World& world);
        Physics::Point spawn(Physics::Point anchor, std::string_view cell = {}, bool tryAnchor = false,
            std::string_view actorId = {}) const;
        std::optional<MovementDelta> simulate(const Movement& movement, double seconds, Physics::Point position,
            Physics::Point inertia, std::string_view actorId = {}, Physics::RecoveryState recovery = {}) const;
        float exteriorLookAhead() const { return mExteriorLookAhead; }
        bool allows(std::string_view character, const Movement& movement) const;

    private:
        static int request(lua_State* lua);
        std::optional<Movement> mPending;
        static int registerValidator(lua_State* lua);
        float mExteriorLookAhead = 0;
        World* mWorld = nullptr;
        LuaUtil::Binding::RegistryRef mSimulate;
        std::vector<LuaUtil::Binding::RegistryRef> mValidators;
    };
}

#endif
