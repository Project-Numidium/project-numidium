#ifndef MWLUA_SOUNDBINDINGS_H
#define MWLUA_SOUNDBINDINGS_H

struct lua_State;

namespace ESM
{
    struct Sound;
}

namespace MWLua
{
    struct Context;

    void pushCoreSoundBindings(const Context& context);

    void pushAmbientPackage(const Context& context);

    void addMutableSoundType(lua_State* lua);

    ESM::Sound tableToSound(lua_State* lua, int index);
}

#endif // MWLUA_SOUNDBINDINGS_H
