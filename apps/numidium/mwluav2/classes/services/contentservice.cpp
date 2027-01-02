#include "contentservice.hpp"

#include <algorithm>

#include <components/lua/binding.hpp>
#include <components/misc/strings/algorithm.hpp>

#include "../../../mwbase/environment.hpp"
#include "../../../mwbase/world.hpp"
#include "../../../mwworld/cell.hpp"
#include "../../../mwworld/esmstore.hpp"

#include <components/esm3/loadcell.hpp>
#include <components/esm3/loadgmst.hpp>
#include <components/esm4/loadcell.hpp>
#include <components/luav2/gameidentity.hpp>

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    namespace
    {
        int hasFile(lua_State* state);
        int getFiles(lua_State* state);
        int getGameId(lua_State* state);
        int getCellName(lua_State* state);
    }

    void registerContentService(lua_State* lua)
    {
        lua_newtable(lua);
        setFunction<hasFile>(lua, "HasFile");
        setFunction<getFiles>(lua, "GetFiles");
        setFunction<getGameId>(lua, "GetGameId");
        setFunction<getCellName>(lua, "GetCellName");
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "ContentService");
    }

    // The title screen has content records but no active world. Never instantiate a cell to label a save.
    std::string cellDisplayName(std::string_view id)
    {
        if (id.starts_with("cell:"))
            id.remove_prefix(5);
        if (id.empty())
            return {};

        const auto& world = *MWBase::Environment::get().getWorld();
        const auto& store = world.getStore();
        const auto& cells = store.get<ESM::Cell>();
        const ESM::Cell* cell = nullptr;
        if (id.starts_with("Esm3ExteriorCell:"))
        {
            try
            {
                cell = cells.search(ESM::RefId::deserializeText(id));
            }
            catch (const std::runtime_error&)
            {
                // An invalid location in one save must not break the whole list.
            }
            if (!cell)
            {
                const auto* fallback = store.get<ESM::GameSetting>().search("sDefaultCellname");
                return fallback ? fallback->mValue.getString() : std::string{};
            }
        }
        else
            cell = cells.search(id);
        if (cell)
            return std::string(world.getCellName(MWWorld::Cell(*cell)));
        if (const auto* location = store.get<ESM4::Cell>().searchCellName(id); location && !location->mFullName.empty())
            return location->mFullName;
        return std::string(id);
    }

    namespace
    {
        int getCellName(lua_State* state)
        {
            pushString(state, cellDisplayName(checkString(state, 2)));
            return 1;
        }

        int getGameId(lua_State* state)
        {
            pushString(state, gameId(MWBase::Environment::get().getWorld()->getContentFiles()));
            return 1;
        }

        int getFiles(lua_State* state)
        {
            lua_newtable(state);
            int index = 0;
            for (const auto& file : MWBase::Environment::get().getWorld()->getContentFiles())
            {
                if (file == "builtin.nscripts")
                    continue;
                pushString(state, file);
                lua_rawseti(state, -2, ++index);
            }
            lua_setreadonly(state, -1, true);
            return 1;
        }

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
