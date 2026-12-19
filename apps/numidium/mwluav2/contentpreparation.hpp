#ifndef NUMIDIUM_MWLUAV2_CONTENTPREPARATION_HPP
#define NUMIDIUM_MWLUAV2_CONTENTPREPARATION_HPP

namespace MWBase
{
    class World;
}

namespace LuaV2
{
    class Runtime;
    void prepareContent(Runtime& runtime, MWBase::World& world);
}

#endif
