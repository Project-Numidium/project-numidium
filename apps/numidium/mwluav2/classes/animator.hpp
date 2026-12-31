#ifndef NUMIDIUM_MWLUAV2_CLASSES_ANIMATOR_HPP
#define NUMIDIUM_MWLUAV2_CLASSES_ANIMATOR_HPP

#include "../../mwworld/ptr.hpp"
#include <glm/vec3.hpp>
#include <optional>

struct lua_State;

namespace LuaV2
{
    class WorldBindings;
    struct Node;
    struct FacePose
    {
        std::optional<glm::dvec3> mTarget;
        std::string mLip, mExpression;
        float mSeconds = 0, mStrength = 0;
    };
    const FacePose* facePose(lua_State* lua, const std::shared_ptr<Node>& actor);
    void registerReplicaAnimation(lua_State* lua, WorldBindings& view);

    class ActorPresentation;
    class Runtime;
    void registerAnimationService(Runtime& runtime, ActorPresentation& presentation);
    MWWorld::Ptr getPresentedActor(lua_State* lua, int index);
}

#endif
