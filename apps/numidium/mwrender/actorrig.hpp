#ifndef NUMIDIUM_MWRENDER_ACTORRIG_HPP
#define NUMIDIUM_MWRENDER_ACTORRIG_HPP

#include <components/lua/binding.hpp>
#include <components/nif/locomotion.hpp>
#include <components/vfs/pathutil.hpp>
namespace Resource
{
    class ResourceSystem;
}

namespace MWRender::Replica
{
    using Path = VFS::Path::Normalized;
    Path meshPath(std::string_view path);

    struct ActorRig
    {
        std::vector<Render::Joint> mJoints;
        std::vector<glm::mat4> mBindWorld;
        std::map<std::uint32_t, size_t> mJointByNode;
        std::map<std::string, size_t, std::less<>> mBones;
        std::map<std::string, Nif::ActorClip, std::less<>> mPoses;
        std::vector<bool> mOverlay;
        std::string mMotionRoot;
        Resource::ResourceSystem* mResources = nullptr;
        bool ensureMotion(const std::string& path) const;
        mutable std::map<std::string, Nif::LocomotionClip, std::less<>> mMotions;
        std::map<std::string, std::vector<std::pair<float, std::string>>, std::less<>> mKeys;
        LuaUtil::Binding::RegistryRef mAvailable;

        void loadMotions(lua_State* lua, Resource::ResourceSystem& resources, const std::string& root,
            const char* fieldName = "Motions");
        void load(lua_State* lua, Resource::ResourceSystem& resources, const Path& skeleton, const char* poses,
            std::string_view upper);
    };
}

#endif
