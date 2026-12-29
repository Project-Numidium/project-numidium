#include "soundservice.hpp"
#include "../animator.hpp"
#include <components/misc/vector.hpp>

#include <components/esm/refid.hpp>
#include <components/lua/binding.hpp>
#include <components/luav2/datatypes/math.hpp>

#include <components/misc/resourcehelpers.hpp>

#include <cmath>
#include <utility>

#include "../../../mwbase/environment.hpp"
#include "../../../mwbase/soundmanager.hpp"

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    namespace
    {
        int playSound(lua_State* state);
        int playSoundFile(lua_State* state);
        int playSoundAt(lua_State* state);
        int playSoundOn(lua_State* state);
        int playMusic(lua_State* state);
        int playVoice(lua_State* state);
        int stopVoice(lua_State* state);
        int isVoiceDone(lua_State* state);
        int isMusicPlaying(lua_State* state);
    }

    void registerSpatialSound(lua_State* lua)
    {
        setFunction<playSoundAt>(lua, "PlaySoundAt");
        setFunction<playSoundOn>(lua, "PlaySoundOn");
    }

    void registerSoundService(lua_State* lua)
    {
        lua_newtable(lua);
        registerSpatialSound(lua);
        setFunction<playSound>(lua, "playSound");
        setFunction<playSoundFile>(lua, "PlaySoundFile");
        setFunction<playVoice>(lua, "PlayVoice");
        setFunction<stopVoice>(lua, "StopVoice");
        setFunction<isVoiceDone>(lua, "IsVoiceDone");
        setFunction<playMusic>(lua, "PlayMusic");
        setFunction<isMusicPlaying>(lua, "IsMusicPlaying");
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "SoundService");
    }

    namespace
    {
        int playVoice(lua_State* state)
        {
            const auto file = checkString(state, 1);
            if (file.empty() || file.find("..") != std::string_view::npos || file.find(':') != std::string_view::npos)
                throw std::runtime_error("Invalid voice asset");
            const VFS::Path::Normalized path(file);
            auto& sound = *MWBase::Environment::get().getSoundManager();
            const auto actor = getPresentedActor(state, 2);
            if (lua_isnoneornil(state, 2))
                sound.say(Misc::ResourceHelpers::correctSoundPath(path));
            else if (!actor.isEmpty())
                sound.say(actor, Misc::ResourceHelpers::correctSoundPath(path));
            return 0;
        }

        int stopVoice(lua_State* state)
        {
            const auto actor = getPresentedActor(state, 1);
            if (lua_isnoneornil(state, 1) || !actor.isEmpty())
                MWBase::Environment::get().getSoundManager()->stopSay(actor);
            return 0;
        }

        int isVoiceDone(lua_State* state)
        {
            // sayActive includes queued 3D streams, before the sound manager's next update.
            const auto actor = getPresentedActor(state, 1);
            lua_pushboolean(state, (actor.isEmpty() && !lua_isnoneornil(state, 1))
                    || !MWBase::Environment::get().getSoundManager()->sayActive(actor));
            return 1;
        }

        int playMusic(lua_State* state)
        {
            const VFS::Path::Normalized path(checkString(state, 1));
            MWBase::Environment::get().getSoundManager()->streamMusic(path, MWSound::MusicType::Normal);
            return 0;
        }

        int isMusicPlaying(lua_State* state)
        {
            lua_pushboolean(state, MWBase::Environment::get().getSoundManager()->isMusicPlaying());
            return 1;
        }

        std::pair<float, float> readVolumeAndPitch(lua_State* state)
        {
            const float volume = lua_isnoneornil(state, 4) ? 1.f : static_cast<float>(checkNumber(state, 4));
            const float pitch = lua_isnoneornil(state, 5) ? 1.f : static_cast<float>(checkNumber(state, 5));
            if (!std::isfinite(volume) || !std::isfinite(pitch) || volume < 0 || pitch <= 0)
                throw std::invalid_argument("Expected non-negative sound volume and positive pitch");
            return { volume, pitch };
        }

        int playSoundOn(lua_State* state)
        {
            const auto id = ESM::RefId::deserializeText(checkString(state, 2));
            const auto actor = getPresentedActor(state, 3);
            const auto [volume, pitch] = readVolumeAndPitch(state);
            lua_pushboolean(state, !id.empty() && !actor.isEmpty()
                && MWBase::Environment::get().getSoundManager()->playSound3D(actor, id, volume, pitch));
            return 1;
        }

        int playSoundAt(lua_State* state)
        {
            const auto id = ESM::RefId::deserializeText(checkString(state, 2));
            const auto point = Math::readPoint(state, 3);
            const auto [volume, pitch] = readVolumeAndPitch(state);
            if (!std::isfinite(point.mX) || !std::isfinite(point.mY) || !std::isfinite(point.mZ))
                throw std::invalid_argument("Expected a finite sound position");
            const Misc::Vec3f position(point.mX, point.mY, point.mZ);
            lua_pushboolean(state, !id.empty()
                && MWBase::Environment::get().getSoundManager()->playSound3D(position, id, volume, pitch));
            return 1;
        }

        int playSoundFile(lua_State* state)
        {
            const VFS::Path::Normalized path(checkString(state, 2));
            const bool started = !path.empty()
                && MWBase::Environment::get().getSoundManager()->playSound(
                    path, 1.f, 1.f, MWSound::Type::Sfx, MWSound::PlayMode::NoEnvNoScaling);
            lua_pushboolean(state, started);
            return 1;
        }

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
