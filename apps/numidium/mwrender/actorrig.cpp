#include "actorrig.hpp"
#include <components/debug/debuglog.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/misc/strings/lower.hpp>
#include <components/nif/extra.hpp>
#include <components/nif/node.hpp>
#include <components/resource/niffilemanager.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/vfs/manager.hpp>

namespace MWRender::Replica
{
    using namespace LuaUtil::Binding;

    Path meshPath(std::string_view path)
    {
        return Misc::ResourceHelpers::correctMeshPath(Path(path));
    }

    bool ActorRig::ensureMotion(const std::string& name) const
    {
        if (mMotions.contains(name))
            return true;
        const auto path = meshPath(name);
        if (!mResources || !mResources->getVFS()->exists(path))
            return false;
        try
        {
            mMotions[name].load(mResources->getNifFileManager()->get(path), mMotionRoot);
            return true;
        }
        catch (const std::exception& error)
        {
            mMotions.erase(name);
            Log(Debug::Warning) << "Skipping motion " << path.value() << ": " << error.what();
            return false;
        }
    }

    void ActorRig::loadMotions(
        lua_State* lua, Resource::ResourceSystem& resources, const std::string& root, const char* fieldName)
    {
        mMotionRoot = root;
        mResources = &resources;
        lua_rawgetfield(lua, -1, fieldName);
        if (lua_isnil(lua, -1))
        {
            lua_pop(lua, 1);
            lua_newtable(lua);
        }
        lua_pushnil(lua);
        while (lua_next(lua, -2))
        {
            const std::string name(checkString(lua, -2));
            const auto path = meshPath(checkString(lua, -1));
            if (resources.getVFS()->exists(path))
            {
                try
                {
                    mMotions[name].load(resources.getNifFileManager()->get(path), root);
                }
                catch (const std::exception& error)
                {
                    mMotions.erase(name);
                    Log(Debug::Warning) << "Skipping motion " << path.value() << ": " << error.what();
                }
            }
            lua_pop(lua, 1);
        }
        lua_pop(lua, 1);
        mMotions.try_emplace("Idle");
        lua_newtable(lua);
        for (const auto& [name, clip] : mMotions)
        {
            lua_pushboolean(lua, true);
            lua_setfield(lua, -2, name.c_str());
        }
        for (const auto& [name, clip] : mPoses)
        {
            lua_pushboolean(lua, true);
            lua_setfield(lua, -2, name.c_str());
        }
        lua_setreadonly(lua, -1, true);
        mAvailable = RegistryRef(lua, -1);
        lua_pop(lua, 1);
    }

    void ActorRig::load(lua_State* lua, Resource::ResourceSystem& resources, const Path& skeleton, const char* poses,
        std::string_view upper)
    {
        auto& files = *resources.getNifFileManager();
        const auto file = files.get(skeleton);
        mJoints = Nif::describeSkeleton(*file);
        for (size_t i = 0; i < mJoints.size(); ++i)
        {
            const auto name = Misc::StringUtils::lowerCase(mJoints[i].mName);
            mBones.emplace(name, i);
            const auto parent = mJoints[i].mParent;
            mBindWorld.push_back(parent == Render::NoParent ? mJoints[i].mBind : mBindWorld[parent] * mJoints[i].mBind);
            mOverlay.push_back(upper.empty() || name == upper || (parent < i && mOverlay[parent]));
        }
        for (const auto& record : file->mRecords)
            if (const auto* node = dynamic_cast<const Nif::NiNode*>(record.get()); node && !node->mCollision.empty())
                if (const auto it = mBones.find(Misc::StringUtils::lowerCase(node->mName)); it != mBones.end())
                    mJointByNode.emplace(node->mRecordIndex, it->second);
        lua_rawgetfield(lua, -1, poses);
        lua_pushnil(lua);
        while (lua_next(lua, -2))
        {
            const std::string name(checkString(lua, -2));
            const auto path = meshPath(checkString(lua, -1));
            if (resources.getVFS()->exists(path))
            {
                try
                {
                    auto& clip = mPoses[name];
                    clip.load(files.get(path));
                    for (const auto& record : clip.mFile->mRecords)
                        if (const auto* keys = dynamic_cast<const Nif::NiTextKeyExtraData*>(record.get()))
                            for (const auto& key : keys->mList)
                                mKeys[name].emplace_back(key.mTime - clip.mStart, key.mText);
                }
                catch (const std::exception& error)
                {
                    mPoses.erase(name);
                    Log(Debug::Warning) << "Skipping pose " << path.value() << ": " << error.what();
                }
            }
            lua_pop(lua, 1);
        }
        lua_pop(lua, 1);
    }
}
