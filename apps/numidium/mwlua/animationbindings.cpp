#include "animationbindings.hpp"
#include <components/misc/rotation.hpp>
#include <components/misc/vector.hpp>

#include "nativefunction.hpp"
#include <components/lua/luastate.hpp>
#include <components/misc/convert.hpp>
#include <components/misc/finitevalues.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/mechanicsmanager.hpp"
#include "../mwbase/world.hpp"

#include "../mwmechanics/character.hpp"

#include "context.hpp"
#include "luamanagerimp.hpp"

namespace MWLua
{
    namespace
    {
        using BlendMask = MWRender::Animation::BlendMask;
        using BoneGroup = MWRender::Animation::BoneGroup;
        using Priority = MWMechanics::Priority;
        using AnimationPriorities = MWRender::Animation::AnimPriority;

        const MWWorld::Ptr& getMutablePtrOrThrow(const Object& object)
        {
            const MWWorld::Ptr& ptr = object.ptr();
            if (!ptr.getRefData().isEnabled())
                throw std::runtime_error("Can't use a disabled object");

            return ptr;
        }

        MWRender::Animation* getMutableAnimationOrThrow(const Object& object)
        {
            const MWWorld::Ptr& ptr = getMutablePtrOrThrow(object);
            auto world = MWBase::Environment::get().getWorld();
            MWRender::Animation* anim = world->getAnimation(ptr);
            if (!anim)
                throw std::runtime_error("Object has no animation");
            return anim;
        }

        const MWRender::Animation* getConstAnimationOrThrow(const Object& object)
        {
            auto world = MWBase::Environment::get().getWorld();
            const MWRender::Animation* anim = world->getAnimation(object.ptr());
            if (!anim)
                throw std::runtime_error("Object has no animation");
            return anim;
        }

        AnimationPriorities getPriorityArgument(const Native::Table& args)
        {
            using namespace LuaUtil::Binding;
            StackGuard guard(args.lua);
            lua_getfield(args.lua, args.index, "priority");
            if (lua_type(args.lua, -1) == LUA_TNUMBER)
                return Native::read<Priority>(args.lua, -1);
            if (!lua_istable(args.lua, -1))
                return Priority::Priority_Default;

            AnimationPriorities priorities(Priority::Priority_Default);
            const int table = lua_gettop(args.lua);
            lua_pushnil(args.lua);
            while (lua_next(args.lua, table))
            {
                const auto group = Native::read<BoneGroup>(args.lua, -2);
                const auto priority = Native::read<Priority>(args.lua, -1);
                if (group < 0 || group >= BoneGroup::Num_BoneGroups)
                    throw std::runtime_error("Invalid bonegroup: " + std::to_string(group));
                priorities[group] = priority;
                lua_pop(args.lua, 1);
            }
            return priorities;
        }
    }

    void pushAnimationPackage(const Context& context)
    {
        using Misc::FiniteFloat;

        lua_State* lua = context.mLua->unsafeState();
        auto mechanics = MWBase::Environment::get().getMechanicsManager();

        lua_newtable(lua);

        Native::constants(lua, "PRIORITY",
            {
                { "Default", static_cast<int>(MWMechanics::Priority::Priority_Default) },
                { "WeaponLowerBody", static_cast<int>(MWMechanics::Priority::Priority_WeaponLowerBody) },
                { "SneakIdleLowerBody", static_cast<int>(MWMechanics::Priority::Priority_SneakIdleLowerBody) },
                { "SwimIdle", static_cast<int>(MWMechanics::Priority::Priority_SwimIdle) },
                { "Jump", static_cast<int>(MWMechanics::Priority::Priority_Jump) },
                { "Movement", static_cast<int>(MWMechanics::Priority::Priority_Movement) },
                { "Hit", static_cast<int>(MWMechanics::Priority::Priority_Hit) },
                { "Weapon", static_cast<int>(MWMechanics::Priority::Priority_Weapon) },
                { "Block", static_cast<int>(MWMechanics::Priority::Priority_Block) },
                { "Knockdown", static_cast<int>(MWMechanics::Priority::Priority_Knockdown) },
                { "Torch", static_cast<int>(MWMechanics::Priority::Priority_Torch) },
                { "Storm", static_cast<int>(MWMechanics::Priority::Priority_Storm) },
                { "Death", static_cast<int>(MWMechanics::Priority::Priority_Death) },
                { "Scripted", static_cast<int>(MWMechanics::Priority::Priority_Scripted) },
            });

        Native::constants(lua, "BLEND_MASK",
            {
                { "LowerBody", static_cast<int>(BlendMask::BlendMask_LowerBody) },
                { "Torso", static_cast<int>(BlendMask::BlendMask_Torso) },
                { "LeftArm", static_cast<int>(BlendMask::BlendMask_LeftArm) },
                { "RightArm", static_cast<int>(BlendMask::BlendMask_RightArm) },
                { "UpperBody", static_cast<int>(BlendMask::BlendMask_UpperBody) },
                { "All", static_cast<int>(BlendMask::BlendMask_All) },
            });

        Native::constants(lua, "BONE_GROUP",
            {
                { "LowerBody", static_cast<int>(BoneGroup::BoneGroup_LowerBody) },
                { "Torso", static_cast<int>(BoneGroup::BoneGroup_Torso) },
                { "LeftArm", static_cast<int>(BoneGroup::BoneGroup_LeftArm) },
                { "RightArm", static_cast<int>(BoneGroup::BoneGroup_RightArm) },
            });

        Native::bind(lua, "hasAnimation", [](const LObject& object) -> bool {
            return MWBase::Environment::get().getWorld()->getAnimation(object.ptr()) != nullptr;
        });

        // equivalent to MWScript's SkipAnim
        Native::bind(lua, "skipAnimationThisFrame", [mechanics](const SelfObject& object) {
            const MWWorld::Ptr& ptr = getMutablePtrOrThrow(object);
            // This sets a flag that is only used during the update pass, so
            // there's no need to queue
            mechanics->skipAnimation(ptr);
        });

        Native::bind(lua, "getTextKeyTime", [](const LObject& object, std::string_view key) -> std::optional<float> {
            float time = getConstAnimationOrThrow(object)->getTextKeyTime(key);
            if (time >= 0.f)
                return time;
            return std::nullopt;
        });
        Native::bind(lua, "isPlaying", [](const LObject& object, std::string_view groupname) {
            return getConstAnimationOrThrow(object)->isPlaying(groupname);
        });
        Native::bind(
            lua, "getCurrentTime", [](const LObject& object, std::string_view groupname) -> std::optional<float> {
                float time = getConstAnimationOrThrow(object)->getCurrentTime(groupname);
                if (time >= 0.f)
                    return time;
                return std::nullopt;
            });
        Native::bind(lua, "isLoopingAnimation", [](const LObject& object, std::string_view groupname) {
            return getConstAnimationOrThrow(object)->isLoopingAnimation(groupname);
        });
        Native::bind(lua, "cancel", [](const SelfObject& object, std::string_view groupname) {
            return getMutableAnimationOrThrow(object)->disable(groupname);
        });
        Native::bind(lua, "setLoopingEnabled", [](const SelfObject& object, std::string_view groupname, bool enabled) {
            return getMutableAnimationOrThrow(object)->setLoopingEnabled(groupname, enabled);
        });
        // MWRender::Animation::getInfo can also return the current speed multiplier, but this is never used.
        Native::bind(
            lua, "getCompletion", [](const LObject& object, std::string_view groupname) -> std::optional<float> {
                float completion = 0.f;
                if (getConstAnimationOrThrow(object)->getInfo(groupname, &completion))
                    return completion;
                return std::nullopt;
            });
        Native::bind(lua, "getLoopCount", [](const LObject& object, std::string groupname) -> std::optional<uint32_t> {
            uint32_t loops = 0;
            if (getConstAnimationOrThrow(object)->getInfo(groupname, nullptr, nullptr, &loops))
                return loops;
            return std::nullopt;
        });
        Native::bind(lua, "getSpeed", [](const LObject& object, std::string groupname) -> std::optional<float> {
            float speed = 0.f;
            if (getConstAnimationOrThrow(object)->getInfo(groupname, nullptr, &speed, nullptr))
                return speed;
            return std::nullopt;
        });
        Native::bind(lua, "setSpeed", [](const SelfObject& object, std::string groupname, const FiniteFloat speed) {
            getMutableAnimationOrThrow(object)->adjustSpeedMult(groupname, speed);
        });
        Native::bind(
            lua, "getActiveGroup", [](const LObject& object, MWRender::BoneGroup boneGroup) -> std::string_view {
                if (boneGroup < 0 || boneGroup >= BoneGroup::Num_BoneGroups)
                    throw std::runtime_error("Invalid bonegroup: " + std::to_string(boneGroup));
                return getConstAnimationOrThrow(object)->getActiveGroup(boneGroup);
            });

        // Clears out the animation queue, and cancel any animation currently playing from the queue
        Native::bind(lua, "clearAnimationQueue", [mechanics](const SelfObject& object, bool clearScripted) {
            const MWWorld::Ptr& ptr = getMutablePtrOrThrow(object);
            mechanics->clearAnimationQueue(ptr, clearScripted);
        });

        // Extended variant of MWScript's PlayGroup and LoopGroup
        Native::bind(lua, "playQueued",
            [mechanics](const SelfObject& object, const std::string& groupname, std::optional<Native::Table> options) {
                const MWWorld::Ptr& ptr = getMutablePtrOrThrow(object);
                if (!options)
                {
                    mechanics->playAnimationGroupLua(
                        ptr, groupname, std::numeric_limits<int>::max(), 1, "start", "stop", false);
                    return;
                }
                mechanics->playAnimationGroupLua(ptr, groupname,
                    options->get_or("loops", std::numeric_limits<uint32_t>::max()), options->get_or("speed", 1.f),
                    options->get_or<std::string>("startKey", "start"), options->get_or<std::string>("stopKey", "stop"),
                    options->get_or("forceLoop", false));
            });

        Native::bind(
            lua, "playBlended", [](const SelfObject& object, std::string_view groupName, const Native::Table& options) {
                uint32_t loops = options.get_or("loops", 0u);
                MWRender::Animation::AnimPriority priority = getPriorityArgument(options);
                BlendMask blendMask = options.get_or("blendMask", BlendMask::BlendMask_All);
                bool autoDisable = options.get_or("autoDisable", true);
                float speed = options.get_or("speed", 1.0f);
                std::string start = options.get_or<std::string>("startKey", "start");
                std::string stop = options.get_or<std::string>("stopKey", "stop");
                float startPoint = options.get_or("startPoint", 0.0f);
                bool forceLoop = options.get_or("forceLoop", false);

                const std::string lowerGroup = Misc::StringUtils::lowerCase(groupName);

                auto animation = getMutableAnimationOrThrow(object);
                animation->play(lowerGroup, priority, blendMask, autoDisable, speed, start, stop, startPoint, loops,
                    forceLoop || animation->isLoopingAnimation(lowerGroup));
            });

        Native::bind(lua, "hasGroup", [](const LObject& object, std::string_view groupname) -> bool {
            const MWRender::Animation* anim = getConstAnimationOrThrow(object);
            return anim->hasAnimation(groupname);
        });

        // Note: This checks the nodemap, and does not read the scene graph itself, and so should be thread safe.
        Native::bind(lua, "hasBone", [](const LObject& object, std::string_view bonename) -> bool {
            const MWRender::Animation* anim = getConstAnimationOrThrow(object);
            return anim->hasNode(bonename);
        });

        Native::bind(lua, "addGlow", [context](const SelfObject& object, const Native::Table& options) {
            auto color = options.get<Misc::Color>("color");
            auto duration = options.get<Misc::FiniteFloat>("duration");
            context.mLuaManager->addAction(
                [object = Object(object), color = color.toVec(), duration = duration] {
                    MWRender::Animation* anim = getMutableAnimationOrThrow(object);
                    anim->addSpellCastGlow(color, duration);
                },
                "addGlowAction");
        });
        Native::bind(lua, "addVfx",
            [context](const SelfObject& object, std::string_view model, std::optional<Native::Table> options) {
                if (options)
                {
                    LuaUtil::Binding::StackGuard guard(options->lua);
                    lua_getfield(options->lua, options->index, "transform");
                    std::optional<glm::dmat4> transform;
                    if (auto matrix = LuaUtil::readMathValue<LuaUtil::TransformM>(options->lua, -1))
                        transform = glm::dmat4(matrix->mM);
                    else if (auto quat = LuaUtil::readMathValue<LuaUtil::TransformQ>(options->lua, -1))
                        transform = glm::dmat4(glm::mat4_cast(quat->mQ));
                    if (transform.has_value()
                        && (glm::any(glm::isnan((*transform)[0])) || glm::any(glm::isnan((*transform)[1]))
                            || glm::any(glm::isnan((*transform)[2])) || glm::any(glm::isnan((*transform)[3]))))
                        throw std::runtime_error("Transform provided for 'addVfx' is invalid");

                    context.mLuaManager->addAction(
                        [object = Object(object), model = std::string(model),
                            effectId = options->get_or<std::string>("vfxId", ""), loop = options->get_or("loop", false),
                            boneName = options->get_or<std::string>("boneName", ""),
                            particleTexture = options->get_or<std::string>("particleTextureOverride", ""),
                            useAmbientLight = options->get_or("useAmbientLight", true),
                            autoTransform = options->get_or("autoTransform", true), transform] {
                            MWRender::Animation* anim = getMutableAnimationOrThrow(object);

                            anim->addEffect(model, effectId, loop, boneName, particleTexture, useAmbientLight,
                                autoTransform, transform);
                        },
                        "addVfxAction");
                }
                else
                {
                    context.mLuaManager->addAction(
                        [object = Object(object), model = std::string(model)] {
                            MWRender::Animation* anim = getMutableAnimationOrThrow(object);
                            anim->addEffect(model, "");
                        },
                        "addVfxAction");
                }
            });

        Native::bind(lua, "removeVfx", [context](const SelfObject& object, std::string_view effectId) {
            context.mLuaManager->addAction(
                [object = Object(object), effectId = std::string(effectId)] {
                    MWRender::Animation* anim = getMutableAnimationOrThrow(object);
                    anim->removeEffect(effectId);
                },
                "removeVfxAction");
        });

        Native::bind(lua, "removeAllVfx", [context](const SelfObject& object) {
            context.mLuaManager->addAction(
                [object = Object(object)] {
                    MWRender::Animation* anim = getMutableAnimationOrThrow(object);
                    anim->removeEffects();
                },
                "removeVfxAction");
        });

        LuaUtil::wrapReadOnly(lua);
    }

    void pushWorldVfxBindings(const Context& context)
    {
        lua_State* lua = context.mLua->unsafeState();
        lua_newtable(lua);

        Native::bind(lua, "remove", [context](std::string vfxId) {
            context.mLuaManager->addAction(
                [vfxId = std::move(vfxId)] { MWBase::Environment::get().getWorld()->removeEffect(vfxId); },
                "numidium.vfx.remove");
        });

        Native::bind(lua, "spawn",
            [context](std::string_view model, const glm::vec3& worldPosIn, std::optional<Native::Table> options) {
                const Misc::Vec3f worldPos = Misc::Convert::fromGlm(worldPosIn);
                if (options)
                {
                    bool magicVfx = options->get_or("mwMagicVfx", true);
                    std::string texture = options->get_or<std::string>("particleTextureOverride", "");
                    float scale = options->get_or("scale", 1.f);
                    std::string vfxId = options->get_or<std::string>("vfxId", "");
                    bool loop = options->get_or("loop", false);
                    bool useAmbientLight = options->get_or("useAmbientLight", true);
                    context.mLuaManager->addAction(
                        [model = VFS::Path::Normalized(model), texture = std::move(texture), worldPos, scale, magicVfx,
                            useAmbientLight, vfxId = std::move(vfxId), loop]() {
                            MWBase::Environment::get().getWorld()->spawnEffect(
                                model, texture, worldPos, scale, magicVfx, useAmbientLight, vfxId, loop);
                        },
                        "numidium.vfx.spawn");
                }
                else
                {
                    context.mLuaManager->addAction(
                        [model = VFS::Path::Normalized(model), worldPos]() {
                            MWBase::Environment::get().getWorld()->spawnEffect(model, "", worldPos, 1.f);
                        },
                        "numidium.vfx.spawn");
                }
            });
    }
}
