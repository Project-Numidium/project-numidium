#ifndef NUMIDIUM_MWLUAV2_SHADERSERVICE_H
#define NUMIDIUM_MWLUAV2_SHADERSERVICE_H

#include "../../../mwrender/nfx.hpp"

#include <filesystem>
#include <map>

struct lua_State;
namespace VFS
{
    class Manager;
}

namespace LuaV2
{
    // Only bundled application scripts can compile local effects or write graphics preferences.
    class ShaderService
    {
        struct Entry
        {
            std::string mSource, mError;
            unsigned mRevision = 0;
            std::optional<std::filesystem::file_time_type> mModified;
            std::shared_ptr<const MWRender::EffectProgram> mProgram;
        };

        const VFS::Manager& mVfs;
        std::string mGame;
        MWRender::EffectChain& mChain;
        MWRender::EffectMetrics& mMetrics;
        std::map<std::string, Entry> mCatalog;

        void refresh(bool force);
        static ShaderService& self(lua_State* lua);
        static int getEffects(lua_State* lua);
        static int setChain(lua_State* lua);
        static int setProfiling(lua_State* lua);
        static int getTimings(lua_State* lua);
        static int getPreferences(lua_State* lua);
        static int savePreferences(lua_State* lua);

    public:
        ShaderService(const VFS::Manager& vfs, const std::vector<std::string>& content, MWRender::EffectChain& chain,
            MWRender::EffectMetrics& metrics);
        void registerService(lua_State* lua);
        void clear()
        {
            mChain.clear();
            mMetrics = {};
        }
    };
}

#endif
