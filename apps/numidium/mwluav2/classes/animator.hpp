#ifndef NUMIDIUM_MWLUAV2_CLASSES_ANIMATOR_HPP
#define NUMIDIUM_MWLUAV2_CLASSES_ANIMATOR_HPP

#include "../../mwworld/ptr.hpp"

struct lua_State;

namespace LuaV2
{
    class ActorPresentation;
    class Runtime;
    void registerAnimationService(Runtime& runtime, ActorPresentation& presentation);
    MWWorld::Ptr voiceActor(lua_State* lua, int index);
}

#endif
