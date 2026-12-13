#include "contentservice.hpp"

#include <algorithm>

#include <components/lua/binding.hpp>
#include <components/misc/strings/algorithm.hpp>

#include "../../../mwbase/environment.hpp"
#include "../../../mwbase/world.hpp"

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    namespace
    {
        int hasFile(lua_State* state);
    }

    void registerContentService(lua_State* lua)
    {
        lua_newtable(lua);
        setFunction<hasFile>(lua, "HasFile");
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "ContentService");
    }

    namespace
    {
        int hasFile(lua_State* state)
        {
            const auto name = checkString(state, 1);
            const auto& files = MWBase::Environment::get().getWorld()->getContentFiles();
            lua_pushboolean(state,
                std::ranges::any_of(files, [&](const auto& file) { return Misc::StringUtils::ciEqual(file, name); }));
            return 1;
        }
    }
}
