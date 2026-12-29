#include "soundbindings.hpp"
#include "nativefunction.hpp"
#include "recordstore.hpp"

#include "types/nativerecord.hpp"

#include "../mwbase/environment.hpp"
#include "../mwbase/soundmanager.hpp"
#include "../mwbase/world.hpp"

#include "../mwworld/esmstore.hpp"

#include <components/esm3/loadsoun.hpp>
#include <components/misc/convert.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/settings/values.hpp>
#include <components/vfs/pathutil.hpp>

#include "luamanagerimp.hpp"
#include "objectvariant.hpp"

namespace
{
    struct PlaySoundArgs
    {
        bool mScale = true;
        bool mLoop = false;
        float mVolume = 1.f;
        float mPitch = 1.f;
        float mTimeOffset = 0.f;
    };

    struct StreamMusicArgs
    {
        float mFade = 1.f;
    };

    MWWorld::Ptr getMutablePtrOrThrow(const MWLua::ObjectVariant& variant)
    {
        if (variant.isLObject())
            throw std::runtime_error("Local scripts can only modify object they are attached to.");

        MWWorld::Ptr ptr = variant.ptr();
        if (ptr.isEmpty())
            throw std::runtime_error("Invalid object");

        return ptr;
    }

    MWWorld::Ptr getPtrOrThrow(const MWLua::ObjectVariant& variant)
    {
        MWWorld::Ptr ptr = variant.ptr();
        if (ptr.isEmpty())
            throw std::runtime_error("Invalid object");

        return ptr;
    }

    PlaySoundArgs getPlaySoundArgs(const std::optional<MWLua::Native::Table>& options)
    {
        PlaySoundArgs args;

        if (options.has_value())
        {
            args.mLoop = options->get_or("loop", false);
            args.mVolume = options->get_or("volume", 1.f);
            args.mPitch = options->get_or("pitch", 1.f);
            args.mTimeOffset = options->get_or("timeOffset", 0.f);
            args.mScale = options->get_or("scale", true);
        }
        return args;
    }

    MWSound::PlayMode getPlayMode(const PlaySoundArgs& args, bool is3D)
    {
        if (is3D)
        {
            if (args.mLoop)
                return MWSound::PlayMode::LoopRemoveAtDistance;
            return MWSound::PlayMode::Normal;
        }

        if (args.mLoop && !args.mScale)
            return MWSound::PlayMode::LoopNoEnvNoScaling;
        else if (args.mLoop)
            return MWSound::PlayMode::LoopNoEnv;
        else if (!args.mScale)
            return MWSound::PlayMode::NoEnvNoScaling;
        return MWSound::PlayMode::NoEnv;
    }

    StreamMusicArgs getStreamMusicArgs(const std::optional<MWLua::Native::Table>& options)
    {
        StreamMusicArgs args;

        if (options.has_value())
        {
            args.mFade = options->get_or("fadeOut", 1.f);
        }
        return args;
    }
}

namespace MWLua
{
    namespace
    {
        template <bool Writable>
        void addUserType(lua_State* lua)
        {
            Types::RecordFields<ESM::Sound, Writable> record(lua, "ESM3_Sound");
            record.idProperty(false);
            record.template field<&ESM::Sound::mData, &ESM::SOUNstruct::mVolume>("volume");
            record.template field<&ESM::Sound::mData, &ESM::SOUNstruct::mMinRange>("minRange");
            record.template field<&ESM::Sound::mData, &ESM::SOUNstruct::mMaxRange>("maxRange");
            record.template property<[](const ESM::Sound& value) {
                return Misc::ResourceHelpers::correctSoundPath(VFS::Path::Normalized(value.mSound));
            },
                [](ESM::Sound& value, lua_State* state, int index) {
                    value.mSound = Misc::ResourceHelpers::soundPathForESM3(LuaUtil::Binding::checkString(state, index));
                }>("fileName");
            record.finish();
        }
    }

    void pushAmbientPackage(const Context& context)
    {
        lua_State* lua = context.mLua->unsafeState();
        lua_getfield(lua, LUA_REGISTRYINDEX, "Numidium.Ambient");
        if (!lua_isnil(lua, -1))
            return;
        lua_pop(lua, 1);
        lua_newtable(lua);

        Native::bind(
            lua, "playSound", [](std::string_view soundId, const std::optional<MWLua::Native::Table>& options) {
                auto args = getPlaySoundArgs(options);
                auto playMode = getPlayMode(args, false);
                ESM::RefId sound = ESM::RefId::deserializeText(soundId);

                MWBase::Environment::get().getSoundManager()->playSound(
                    sound, args.mVolume, args.mPitch, MWSound::Type::Sfx, playMode, args.mTimeOffset);
            });
        Native::bind(
            lua, "playSoundFile", [](std::string_view fileName, const std::optional<MWLua::Native::Table>& options) {
                auto args = getPlaySoundArgs(options);
                auto playMode = getPlayMode(args, false);

                MWBase::Environment::get().getSoundManager()->playSound(VFS::Path::Normalized(fileName), args.mVolume,
                    args.mPitch, MWSound::Type::Sfx, playMode, args.mTimeOffset);
            });

        Native::bind(lua, "stopSound", [](std::string_view soundId) {
            ESM::RefId sound = ESM::RefId::deserializeText(soundId);
            MWBase::Environment::get().getSoundManager()->stopSound3D(MWWorld::Ptr(), sound);
        });
        Native::bind(lua, "stopSoundFile", [](std::string_view fileName) {
            MWBase::Environment::get().getSoundManager()->stopSound3D(MWWorld::Ptr(), VFS::Path::Normalized(fileName));
        });

        Native::bind(lua, "isSoundPlaying", [](std::string_view soundId) {
            ESM::RefId sound = ESM::RefId::deserializeText(soundId);
            return MWBase::Environment::get().getSoundManager()->getSoundPlaying(MWWorld::Ptr(), sound);
        });
        Native::bind(lua, "isSoundFilePlaying", [](std::string_view fileName) {
            return MWBase::Environment::get().getSoundManager()->getSoundPlaying(
                MWWorld::Ptr(), VFS::Path::Normalized(fileName));
        });

        Native::bind(
            lua, "streamMusic", [](std::string_view fileName, const std::optional<MWLua::Native::Table>& options) {
                auto args = getStreamMusicArgs(options);
                MWBase::SoundManager* sndMgr = MWBase::Environment::get().getSoundManager();
                sndMgr->streamMusic(VFS::Path::Normalized(fileName), MWSound::MusicType::Normal, args.mFade);
            });

        Native::bind(lua, "say",
            [luaManager = context.mLuaManager](std::string_view fileName, std::optional<std::string_view> text) {
                MWBase::Environment::get().getSoundManager()->say(VFS::Path::Normalized(fileName));
                if (text && Settings::gui().mSubtitles)
                    luaManager->addUIMessage(*text);
            });

        Native::bind(
            lua, "stopSay", []() { MWBase::Environment::get().getSoundManager()->stopSay(MWWorld::ConstPtr()); });
        Native::bind(lua, "isSayActive",
            []() { return MWBase::Environment::get().getSoundManager()->sayActive(MWWorld::ConstPtr()); });

        Native::bind(
            lua, "isMusicPlaying", []() { return MWBase::Environment::get().getSoundManager()->isMusicPlaying(); });

        Native::bind(lua, "stopMusic", []() {
            MWBase::SoundManager* sndMgr = MWBase::Environment::get().getSoundManager();
            if (sndMgr->getMusicType() == MWSound::MusicType::MWScript)
                return;

            sndMgr->stopMusic();
        });

        LuaUtil::wrapReadOnly(lua);
        lua_pushvalue(lua, -1);
        lua_setfield(lua, LUA_REGISTRYINDEX, "Numidium.Ambient");
    }

    void pushCoreSoundBindings(const Context& context)
    {
        lua_State* lua = context.mLua->unsafeState();
        lua_newtable(lua);

        Native::bind(lua, "isEnabled", []() { return MWBase::Environment::get().getSoundManager()->isEnabled(); });

        Native::bind(lua, "playSound3d",
            [](std::string_view soundId, const Native::Value& objectOrPosition,
                const std::optional<MWLua::Native::Table>& options) {
                auto args = getPlaySoundArgs(options);
                auto playMode = getPlayMode(args, true);

                ESM::RefId sound = ESM::RefId::deserializeText(soundId);

                if (readGameObject(objectOrPosition.lua, objectOrPosition.index))
                {
                    MWWorld::Ptr ptr
                        = getMutablePtrOrThrow(ObjectVariant(objectOrPosition.lua, objectOrPosition.index));
                    MWBase::Environment::get().getSoundManager()->playSound3D(
                        ptr, sound, args.mVolume, args.mPitch, MWSound::Type::Sfx, playMode, args.mTimeOffset);
                }
                else if (auto position
                    = LuaUtil::readMathValue<glm::vec3>(objectOrPosition.lua, objectOrPosition.index))
                    MWBase::Environment::get().getSoundManager()->playSound3D(Misc::Convert::fromGlm(*position), sound,
                        args.mVolume, args.mPitch, MWSound::Type::Sfx, playMode, args.mTimeOffset);
            });
        Native::bind(lua, "playSoundFile3d",
            [](std::string_view fileName, const Native::Value& object,
                const std::optional<MWLua::Native::Table>& options) {
                auto args = getPlaySoundArgs(options);
                auto playMode = getPlayMode(args, true);
                MWWorld::Ptr ptr = getMutablePtrOrThrow(ObjectVariant(object.lua, object.index));

                MWBase::Environment::get().getSoundManager()->playSound3D(ptr, VFS::Path::Normalized(fileName),
                    args.mVolume, args.mPitch, MWSound::Type::Sfx, playMode, args.mTimeOffset);
            });

        Native::bind(lua, "stopSound3d", [](std::string_view soundId, const Native::Value& object) {
            ESM::RefId sound = ESM::RefId::deserializeText(soundId);
            MWWorld::Ptr ptr = getMutablePtrOrThrow(ObjectVariant(object.lua, object.index));
            MWBase::Environment::get().getSoundManager()->stopSound3D(ptr, sound);
        });
        Native::bind(lua, "stopSoundFile3d", [](std::string_view fileName, const Native::Value& object) {
            MWWorld::Ptr ptr = getMutablePtrOrThrow(ObjectVariant(object.lua, object.index));
            MWBase::Environment::get().getSoundManager()->stopSound3D(ptr, VFS::Path::Normalized(fileName));
        });

        Native::bind(lua, "isSoundPlaying", [](std::string_view soundId, const Native::Value& object) {
            ESM::RefId sound = ESM::RefId::deserializeText(soundId);
            const MWWorld::Ptr& ptr = getPtrOrThrow(ObjectVariant(object.lua, object.index));
            return MWBase::Environment::get().getSoundManager()->getSoundPlaying(ptr, sound);
        });
        Native::bind(lua, "isSoundFilePlaying", [](std::string_view fileName, const Native::Value& object) {
            const MWWorld::Ptr& ptr = getPtrOrThrow(ObjectVariant(object.lua, object.index));
            return MWBase::Environment::get().getSoundManager()->getSoundPlaying(ptr, VFS::Path::Normalized(fileName));
        });

        Native::bind(lua, "say",
            [luaManager = context.mLuaManager](
                std::string_view fileName, const Native::Value& object, std::optional<std::string_view> text) {
                MWWorld::Ptr ptr = getMutablePtrOrThrow(ObjectVariant(object.lua, object.index));
                MWBase::Environment::get().getSoundManager()->say(ptr, VFS::Path::Normalized(fileName));
                if (text && Settings::gui().mSubtitles)
                    luaManager->addUIMessage(*text);
            });
        Native::bind(lua, "stopSay", [](const Native::Value& object) {
            MWWorld::Ptr ptr = getMutablePtrOrThrow(ObjectVariant(object.lua, object.index));
            MWBase::Environment::get().getSoundManager()->stopSay(ptr);
        });
        Native::bind(lua, "isSayActive", [](const Native::Value& object) {
            const MWWorld::Ptr& ptr = getPtrOrThrow(ObjectVariant(object.lua, object.index));
            return MWBase::Environment::get().getSoundManager()->sayActive(ptr);
        });

        addRecordFunctionBinding<ESM::Sound>(lua);

        // Sound record
        addUserType<false>(lua);

        LuaUtil::wrapReadOnly(lua);
    }

    void addMutableSoundType(lua_State* lua)
    {
        addUserType<true>(lua);
    }

    ESM::Sound tableToSound(lua_State* lua, int index)
    {
        const Types::DraftTable rec(lua, index);
        auto sound = rec.fromTemplate<ESM::Sound>();
        rec.assign("volume", sound.mData.mVolume);
        rec.assign("minRange", sound.mData.mMinRange);
        rec.assign("maxRange", sound.mData.mMaxRange);
        if (auto name = rec.get<std::string>("fileName"))
            sound.mSound = Misc::ResourceHelpers::soundPathForESM3(*name);
        return sound;
    }
}
