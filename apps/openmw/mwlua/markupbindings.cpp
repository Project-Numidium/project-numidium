#include "markupbindings.hpp"

#include <components/lua/binding.hpp>
#include <components/lua/yamlloader.hpp>
#include <components/vfs/manager.hpp>
#include <components/vfs/pathutil.hpp>

namespace MWLua
{
    namespace
    {
        int loadYaml(lua_State* lua)
        {
            const auto* vfs = static_cast<const VFS::Manager*>(lua_touserdata(lua, lua_upvalueindex(1)));
            const std::string_view fileName = LuaUtil::Binding::checkString(lua, 1);
            Files::IStreamPtr file = vfs->get(VFS::Path::Normalized(fileName));
            LuaUtil::pushYaml(lua, *file);
            return 1;
        }

        int decodeYaml(lua_State* lua)
        {
            const std::string_view input = LuaUtil::Binding::checkString(lua, 1);
            LuaUtil::pushYaml(lua, std::string(input));
            return 1;
        }
    }

    void pushMarkupPackage(lua_State* lua, const VFS::Manager& vfs)
    {
        lua_createtable(lua, 0, 2);
        lua_pushlightuserdata(lua, const_cast<VFS::Manager*>(&vfs));
        LuaUtil::Binding::setFunction<loadYaml>(lua, "loadYaml", 1);
        LuaUtil::Binding::setFunction<decodeYaml>(lua, "decodeYaml");
    }
}
