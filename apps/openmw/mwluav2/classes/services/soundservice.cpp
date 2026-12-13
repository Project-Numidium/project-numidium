#include "soundservice.hpp"

#include <components/esm/refid.hpp>
#include <components/lua/binding.hpp>

#include "../../../mwbase/environment.hpp"
#include "../../../mwbase/soundmanager.hpp"

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    namespace
    {
        int playSound(lua_State* state);
    }

    void registerSoundService(lua_State* lua)
    {
        lua_newtable(lua);
        setFunction<playSound>(lua, "playSound");
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "SoundService");
    }

    namespace
    {
        int playSound(lua_State* state)
        {
            const auto soundId = ESM::RefId::deserializeText(checkString(state, 1));
            const bool started = !soundId.empty()
                && MWBase::Environment::get().getSoundManager()->playSound(
                    soundId, 1.f, 1.f, MWSound::Type::Sfx, MWSound::PlayMode::NoEnvNoScaling);
            lua_pushboolean(state, started);
            return 1;
        }
    }
}
