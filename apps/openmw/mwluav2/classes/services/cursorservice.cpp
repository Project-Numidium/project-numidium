#include "cursorservice.hpp"

#include <cmath>
#include <string_view>
#include <utility>

#include "../../bindingcontext.hpp"
#include <components/vfs/manager.hpp>

#include "../../../mwbase/environment.hpp"
#include "../../../mwgui/windowmanagerimp.hpp"

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    struct Cursor
    {
        std::string mName;
        std::string mResourceName;
        std::string mSource;
        int mWidth;
        int mHeight;
        int mHotspotX;
        int mHotspotY;
        double mRotation;
    };

    namespace
    {
        constexpr char cursorType[] = "LuaV2.Cursor";
        constexpr char serviceType[] = "LuaV2.CursorService";

        int indexCursor(lua_State* state);
        int equalCursors(lua_State* state);
    }

    void CursorService::registerTypes(lua_State* lua)
    {
        beginMetatable(lua, cursorType);
        setFunction<indexCursor>(lua, "__index");
        setFunction<equalCursors>(lua, "__eq");
        lua_pop(lua, 1);

        beginMetatable(lua, serviceType);
        setFunction<indexService>(lua, "__index");
        setFunction<assignService>(lua, "__newindex");
        lua_pop(lua, 1);
    }

    void CursorService::registerService(lua_State* lua)
    {
        pushUserdata(lua, serviceType, this);
        lua_setfield(lua, -2, "CursorService");
    }

    namespace
    {
        CursorService& service(lua_State* lua)
        {
            return *handle<CursorService*>(lua, 1, serviceType);
        }

        MWGui::WindowManager& windows()
        {
            return static_cast<MWGui::WindowManager&>(*MWBase::Environment::get().getWindowManager());
        }

        std::pair<int, int> readPoint(lua_State* lua, const char* key)
        {
            lua_rawgetfield(lua, 2, key);
            if (!lua_istable(lua, -1))
                throw std::runtime_error(std::format("Cursor {} must be a table with X and Y fields", key));
            lua_rawgetfield(lua, -1, "X");
            const int x = checkInteger<int>(lua, -1);
            lua_pop(lua, 1);
            lua_rawgetfield(lua, -1, "Y");
            const int y = checkInteger<int>(lua, -1);
            lua_pop(lua, 2);
            return { x, y };
        }
    }

    int CursorService::indexService(lua_State* lua)
    {
        const auto key = checkString(lua, 2);
        if (key == "DefaultCursor")
            pushCursor(lua, service(lua).mDefaultCursor);
        else if (key == "RegisterCursor")
            pushFunction<registerCursor>(lua);
        else
            lua_pushnil(lua);
        return 1;
    }

    int CursorService::assignService(lua_State* lua)
    {
        if (checkString(lua, 2) != "DefaultCursor")
            throw std::runtime_error("Only CursorService.DefaultCursor is writable");
        service(lua).mDefaultCursor = readCursor(lua, 3);
        return 0;
    }

    int CursorService::registerCursor(lua_State* lua)
    {
        pushCursor(lua, service(lua).readCustomCursor(lua));
        return 1;
    }

    CursorService::CursorService(const VFS::Manager* vfs)
        : mVfs(vfs)
    {
    }

    CursorHandle CursorService::readCustomCursor(lua_State* lua)
    {
        luaL_checktype(lua, 2, LUA_TTABLE);
        lua_rawgetfield(lua, 2, "Source");
        const VFS::Path::Normalized source(checkString(lua, -1));
        lua_pop(lua, 1);
        if (!mVfs->exists(source))
            throw std::runtime_error(std::format("Cursor texture does not exist: {}", source.value()));

        const auto [width, height] = readPoint(lua, "Size");
        const auto [x, y] = readPoint(lua, "Hotspot");
        if (width <= 0 || height <= 0 || width > 128 || height > 128)
            throw std::runtime_error("Cursor size must be between 1 and 128 pixels on each axis");
        if (x < 0 || y < 0 || x >= width || y >= height)
            throw std::runtime_error("Cursor hotspot must be inside the cursor");

        lua_rawgetfield(lua, 2, "Rotation");
        const double rotation = lua_isnil(lua, -1) ? 0. : checkNumber(lua, -1);
        lua_pop(lua, 1);
        if (!std::isfinite(rotation))
            throw std::runtime_error("Cursor rotation must be finite");

        const auto resource = "lua_v2_custom_cursor_" + std::to_string(++mNextId);
        lua_rawgetfield(lua, 2, "Name");
        std::string name(lua_isnil(lua, -1) ? std::string_view(resource) : checkString(lua, -1));
        lua_pop(lua, 1);
        return std::make_shared<Cursor>(
            Cursor{ std::move(name), resource, source.value(), width, height, x, y, std::fmod(rotation, 360.) });
    }

    namespace
    {
        int indexCursor(lua_State* state)
        {
            const auto cursor = readCursor(state, 1);
            const auto key = checkString(state, 2);
            if (key != "Name")
                throw std::runtime_error(std::format("Unknown cursor property '{}'", key));
            pushString(state, cursor->mName);
            return 1;
        }

        int equalCursors(lua_State* state)
        {
            lua_pushboolean(state, readCursor(state, 1) == readCursor(state, 2));
            return 1;
        }
    }

    std::string_view CursorService::ensureCreated(const CursorHandle& cursor)
    {
        if (!cursor)
            return {};
        if (!mCreated.contains(cursor->mResourceName))
        {
            windows().createLuaCursor(cursor->mResourceName, cursor->mSource, cursor->mWidth, cursor->mHeight,
                cursor->mHotspotX, cursor->mHotspotY, -cursor->mRotation);
            mCreated.emplace(cursor->mResourceName, cursor);
        }
        return cursor->mResourceName;
    }

    void CursorService::update(const CursorHandle& cursor)
    {
        if (!cursor && !mDefaultCursor && mCreated.empty())
            return;
        auto& manager = windows();
        manager.setLuaV2Cursor(ensureCreated(cursor), ensureCreated(mDefaultCursor));
        std::erase_if(mCreated, [&](const auto& entry) {
            if (!entry.second.expired())
                return false;
            manager.removeLuaCursor(entry.first);
            return true;
        });
    }

    void CursorService::clear()
    {
        mDefaultCursor.reset();
        if (mCreated.empty())
            return;
        auto& manager = windows();
        manager.setLuaV2Cursor({}, {});
        for (const auto& [name, cursor] : mCreated)
            manager.removeLuaCursor(name);
        mCreated.clear();
    }

    void pushCursor(lua_State* lua, const CursorHandle& cursor)
    {
        if (cursor)
            pushUserdata(lua, cursorType, cursor);
        else
            lua_pushnil(lua);
    }

    CursorHandle readCursor(lua_State* lua, int index)
    {
        if (lua_isnil(lua, index))
            return {};
        const auto* cursor = static_cast<const CursorHandle*>(testUserdata(lua, index, cursorType));
        if (!cursor)
            throw std::runtime_error("Expected a CursorService cursor");
        return *cursor;
    }
}
