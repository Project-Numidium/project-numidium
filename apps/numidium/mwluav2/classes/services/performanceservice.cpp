#include "performanceservice.hpp"

#include <components/lua/binding.hpp>
#include <components/misc/performance.hpp>

#ifdef _WIN32
#include <windows.h>

#include <psapi.h>
#elif defined(__linux__)
#include <fstream>
#include <unistd.h>
#endif

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    namespace
    {
        Misc::Performance& performance(lua_State* lua)
        {
            return *static_cast<Misc::Performance*>(lua_touserdata(lua, lua_upvalueindex(1)));
        }

        int setMonitoring(lua_State* lua)
        {
            performance(lua).monitor(checkBoolean(lua, 2), checkBoolean(lua, 3), checkBoolean(lua, 4));
            return 0;
        }

        std::optional<double> residentBytes()
        {
#ifdef _WIN32
            PROCESS_MEMORY_COUNTERS counters{};
            if (K32GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)))
                return static_cast<double>(counters.WorkingSetSize);
#elif defined(__linux__)
            std::ifstream stat("/proc/self/statm");
            double total, resident;
            const long pageSize = sysconf(_SC_PAGESIZE);
            if (pageSize > 0 && stat >> total >> resident)
                return resident * pageSize;
#endif
            return std::nullopt;
        }

        int getSnapshot(lua_State* lua)
        {
            const auto& p = performance(lua);
            lua_createtable(lua, 0, 32);
            auto number = [&](const char* name, double value) {
                lua_pushnumber(lua, value);
                lua_setfield(lua, -2, name);
            };
            lua_pushstring(lua, p.mDevice.c_str());
            lua_setfield(lua, -2, "Device");
            number("Width", p.mWidth);
            number("Height", p.mHeight);
            lua_createtable(lua, static_cast<int>(p.mCount), 0);
            for (size_t i = 0; i < p.mCount; ++i)
            {
                lua_pushnumber(lua, p.mIntervals[(p.mNext + p.mIntervals.size() - p.mCount + i) % p.mIntervals.size()]);
                lua_rawseti(lua, -2, static_cast<int>(i + 1));
            }
            lua_setreadonly(lua, -1, true);
            lua_setfield(lua, -2, "FrameTimes");
            if (p.mDetailed)
            {
                const auto& t = p.mRender;
                number("Wait", t.mWait);
                number("Scene", t.mScene);
                number("Compile", t.mCompile);
                number("UI", t.mUi);
                number("Acquire", t.mAcquire);
                number("RecordSubmit", t.mSubmit);
                number("Present", t.mPresent);
                if (p.mCpu.mSimulation)
                    number("LocalSimulation", *p.mCpu.mSimulation);
                if (p.mCpu.mMovement)
                    number("PlayerMovement", *p.mCpu.mMovement);
                if (p.mCpu.mPhysics)
                    number("RigidBodyPhysics", *p.mCpu.mPhysics);
                if (p.mCpu.mScripts)
                    number("ClientPreRender", *p.mCpu.mScripts);
                if (const auto& gpu = t.mGpu)
                {
                    number("GPU", gpu->mTotal);
                    number("GPUPrepare", gpu->mPrepare);
                    number("GPUShadows", gpu->mShadows);
                    number("GPUReflection", gpu->mReflection);
                    number("GPUMain", gpu->mMain);
                }
                number("CachedCascades", p.mCascadeHits);
                number("Cascades", p.mCascadeCount);
                number("ReflectionCoverage", p.mReflectionCoverage);
                if (p.mPages.mReady || p.mModels.mReady)
                {
                    number("Visible", p.mPages.mVisible + p.mModels.mVisible);
                    number("Culled",
                        (p.mPages.mReady ? p.mPages.mOpaque - p.mPages.mVisible : 0)
                            + (p.mModels.mReady ? p.mModels.mOpaque - p.mModels.mVisible : 0));
                    number("Triangles", p.mPages.mTriangles + p.mModels.mTriangles);
                    number("Draws", p.mPages.mDraws + p.mModels.mDraws);
                }
            }
            if (p.mResources || p.mDetailed)
            {
                number("ModelPlacements", p.mModels.mPlacements);
                number("Pages", p.mPages.mRegions);
                number("Placements", p.mPages.mPlacements);
                number("DrawGroups", p.mPages.mGroups + p.mModels.mGroups);
                number("Runs", p.mPages.mRuns + p.mModels.mRuns);
                number("TerrainChunks", p.mTerrain);
                number("TerrainTextures", p.mTextures);
            }
            if (p.mResources)
            {
                if (const auto memory = residentBytes())
                    number("ResidentBytes", *memory);
                Misc::Performance::Resources resources;
                if (p.mReadResources)
                    p.mReadResources(resources);
                lua_newtable(lua);
                for (const auto& [name, value] : resources.mValues)
                    number(name.c_str(), value);
                lua_setreadonly(lua, -1, true);
                lua_setfield(lua, -2, "Resources");
            }
            lua_setreadonly(lua, -1, true);
            return 1;
        }
    }

    void registerPerformanceService(lua_State* lua, Misc::Performance& service)
    {
        lua_newtable(lua);
        lua_pushlightuserdata(lua, &service);
        setFunction<setMonitoring>(lua, "SetMonitoring", 1);
        lua_pushlightuserdata(lua, &service);
        setFunction<getSnapshot>(lua, "GetSnapshot", 1);
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "PerformanceService");
    }
}
