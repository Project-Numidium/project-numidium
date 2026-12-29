#include "shaderservice.hpp"

#include <components/lua/binding.hpp>
#include <components/luav2/datatypes/math.hpp>
#include <components/luav2/gameidentity.hpp>
#include <components/settings/shadermanager.hpp>
#include <components/vfs/manager.hpp>
#include <components/vfs/recursivedirectoryiterator.hpp>

#include <algorithm>
#include <set>
#include <stdexcept>

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    ShaderService::ShaderService(const VFS::Manager& vfs, const std::vector<std::string>& content,
        MWRender::EffectChain& chain, MWRender::EffectMetrics& metrics)
        : mVfs(vfs)
        , mGame(gameId(content))
        , mChain(chain)
        , mMetrics(metrics)
    {
    }

    void ShaderService::registerService(lua_State* lua)
    {
        lua_newtable(lua);
        lua_pushlightuserdata(lua, this);
        setFunction<getEffects>(lua, "GetEffects", 1);
        lua_pushlightuserdata(lua, this);
        setFunction<setChain>(lua, "SetChain", 1);
        lua_pushlightuserdata(lua, this);
        setFunction<setProfiling>(lua, "SetProfiling", 1);
        lua_pushlightuserdata(lua, this);
        setFunction<getTimings>(lua, "GetTimings", 1);
        lua_pushlightuserdata(lua, this);
        setFunction<getPreferences>(lua, "GetPreferences", 1);
        lua_pushlightuserdata(lua, this);
        setFunction<savePreferences>(lua, "SavePreferences", 1);
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "ShaderService");
    }

    ShaderService& ShaderService::self(lua_State* lua)
    {
        return *static_cast<ShaderService*>(lua_touserdata(lua, lua_upvalueindex(1)));
    }

    void ShaderService::refresh(bool force)
    {
        for (const auto& path : mVfs.getRecursiveDirectoryIterator(std::string_view("shaders/effects/")))
        {
            if (!path.value().ends_with(".nfx"))
                continue;
            const std::string id(path.value());
            auto& entry = mCatalog[id];
            try
            {
                const auto modified = mVfs.getLastModified(path);
                if (!force && entry.mModified == modified)
                    continue;
                entry.mModified.reset();
                auto stream = mVfs.get(path);
                std::string source(65537, '\0');
                stream->read(source.data(), source.size());
                source.resize(static_cast<std::size_t>(stream->gcount()));
                if (source.size() > 65536 || stream->bad())
                    throw std::runtime_error("Cannot read effect or file exceeds 64 KiB");
                std::erase(source, '\r');
                entry.mModified = modified;
                if (source == entry.mSource && !source.empty())
                    continue;
                entry.mSource = std::move(source);
                entry.mError.clear();
                entry.mProgram = MWRender::compileEffect(entry.mSource, mGame);
                ++entry.mRevision;
                if (entry.mProgram)
                    Log(Debug::Verbose) << "NFX compiled " << id;
            }
            catch (const std::exception& error)
            {
                // Leave the active pipeline and last successful parameter layout intact.
                if (!entry.mModified)
                    entry.mSource.clear();
                if (entry.mError == error.what())
                    continue;
                entry.mError = error.what();
                Log(Debug::Warning) << "NFX " << id << ": " << entry.mError;
            }
        }
    }

    int ShaderService::getEffects(lua_State* lua)
    {
        auto& service = self(lua);
        service.refresh(lua_isnoneornil(lua, 2) || checkBoolean(lua, 2));
        lua_newtable(lua);
        const auto text = [&](const char* key, std::string_view value) {
            pushString(lua, value);
            lua_setfield(lua, -2, key);
        };
        const auto number = [&](const char* key, double value) {
            lua_pushnumber(lua, value);
            lua_setfield(lua, -2, key);
        };
        int index = 0;
        for (const auto& [id, entry] : service.mCatalog)
        {
            const auto& program = entry.mProgram;
            if (!program && entry.mError.empty())
                continue;
            lua_newtable(lua);
            text("Id", id);
            number("Revision", entry.mRevision);
            text("Name", program ? program->mName : id);
            if (!entry.mError.empty())
                text("Error", entry.mError);
            if (program)
            {
                text("Stage", program->mHdr ? "hdr" : "display");
                text("Author", program->mAuthor);
                text("Description", program->mDescription);
                number("Divisor", program->mDivisor);
            }
            lua_newtable(lua);
            int paramIndex = 0;
            if (program)
                for (const auto& p : program->mParameters)
                {
                    lua_newtable(lua);
                    text("Id", p.mId);
                    text("Label", p.mLabel);
                    number("Minimum", p.mMin);
                    number("Maximum", p.mMax);
                    number("Default", p.mDefault);
                    number("Step", p.mStep);
                    lua_rawseti(lua, -2, ++paramIndex);
                }
            lua_setfield(lua, -2, "Parameters");
            lua_rawseti(lua, -2, ++index);
        }
        return 1;
    }

    int ShaderService::setChain(lua_State* lua)
    {
        auto& service = self(lua);
        luaL_checktype(lua, 2, LUA_TTABLE);
        const int count = lua_objlen(lua, 2);
        if (count > static_cast<int>(MWRender::maxEffectPasses))
            throw std::runtime_error("At most eight shader passes are supported");
        MWRender::EffectChain next;
        std::set<std::string> used;
        for (int i = 1; i <= count; ++i)
        {
            lua_rawgeti(lua, 2, i);
            luaL_checktype(lua, -1, LUA_TTABLE);
            lua_getfield(lua, -1, "Id");
            const std::string id(checkString(lua, -1));
            lua_pop(lua, 1);
            const auto it = service.mCatalog.find(id);
            if (it == service.mCatalog.end() || !it->second.mProgram || !used.insert(id).second)
                throw std::runtime_error("Missing, invalid or duplicate effect: " + id);
            const auto& program = it->second.mProgram;
            if (!next.empty() && program->mHdr && !next.back().mProgram->mHdr)
                throw std::runtime_error("HDR passes must precede display passes");
            auto& pass = next.emplace_back();
            pass.mProgram = program;
            lua_getfield(lua, -1, "Values");
            if (!lua_isnil(lua, -1))
                luaL_checktype(lua, -1, LUA_TTABLE);
            size_t slot = 0;
            for (const auto& p : program->mParameters)
            {
                float value = p.mDefault;
                if (!lua_isnil(lua, -1))
                {
                    lua_getfield(lua, -1, p.mId.c_str());
                    if (!lua_isnil(lua, -1))
                        value = static_cast<float>(Math::number(lua, -1));
                    lua_pop(lua, 1);
                }
                if (!(value >= p.mMin && value <= p.mMax))
                    throw std::runtime_error("Invalid value for " + p.mId);
                pass.mValues[slot++] = value;
            }
            lua_pop(lua, 2);
        }
        service.mChain = std::move(next);
        return 0;
    }

    int ShaderService::setProfiling(lua_State* lua)
    {
        self(lua).mMetrics.mEnabled = checkBoolean(lua, 2);
        return 0;
    }

    int ShaderService::getTimings(lua_State* lua)
    {
        const auto& metrics = self(lua).mMetrics;
        if (metrics.mTotal)
            lua_pushnumber(lua, *metrics.mTotal);
        else
            lua_pushnil(lua);
        lua_newtable(lua);
        int index = 0;
        for (const auto& elapsed : metrics.mPasses)
        {
            if (!elapsed)
                break;
            lua_pushnumber(lua, *elapsed);
            lua_rawseti(lua, -2, ++index);
        }
        return 2;
    }

    int ShaderService::getPreferences(lua_State* lua)
    {
        const auto value = Settings::ShaderManager::get().getValue<std::string>("nfx-v1", self(lua).mGame);
        if (value)
            pushString(lua, *value);
        else
            lua_pushnil(lua);
        return 1;
    }

    int ShaderService::savePreferences(lua_State* lua)
    {
        const std::string data(checkString(lua, 2));
        if (data.size() > 65536)
            throw std::runtime_error("Shader preferences exceed 64 KiB");
        auto& settings = Settings::ShaderManager::get();
        lua_pushboolean(lua, settings.setValue("nfx-v1", self(lua).mGame, data) && settings.save());
        return 1;
    }
}
