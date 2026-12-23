#include "inventoryviewservice.hpp"

#include "../../../mwbase/environment.hpp"
#include "../../../mwbase/world.hpp"
#include "../../../mwgui/settings.hpp"
#include "../../../mwgui/windowmanagerimp.hpp"
#include "../../../mwworld/class.hpp"
#include "../ui.hpp"

#include <components/lua/binding.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/settings/values.hpp>
#include <components/vfs/manager.hpp>

namespace LuaV2
{
    using namespace LuaUtil::Binding;
    namespace
    {
        int enable(lua_State* lua);
        int getMode(lua_State* lua);
        int close(lua_State* lua);
        int isVisible(lua_State* lua);
        int isAllowed(lua_State* lua);
        int isForcedHidden(lua_State* lua);
        int toggleVisible(lua_State* lua);
        int toggleMaximized(lua_State* lua);
        int isPinned(lua_State* lua);
        int setPinned(lua_State* lua);
        int getWindowBounds(lua_State* lua);
        int setWindowBounds(lua_State* lua);
        int resolveIcon(lua_State* lua);
        int getArmorRating(lua_State* lua);
    }

    void registerInventoryViewService(lua_State* lua, UiRuntime& ui)
    {
        lua_newtable(lua);
        lua_pushlightuserdata(lua, &ui);
        setFunction<enable>(lua, "Enable", 1);
        lua_pushlightuserdata(lua, &ui);
        setFunction<getMode>(lua, "GetMode", 1);
        setFunction<close>(lua, "Close");
        setFunction<isVisible>(lua, "IsVisible");
        setFunction<isAllowed>(lua, "IsAllowed");
        setFunction<isForcedHidden>(lua, "IsForcedHidden");
        setFunction<toggleVisible>(lua, "ToggleVisible");
        setFunction<toggleMaximized>(lua, "ToggleMaximized");
        setFunction<isPinned>(lua, "IsPinned");
        setFunction<setPinned>(lua, "SetPinned");
        setFunction<getWindowBounds>(lua, "GetWindowBounds");
        setFunction<setWindowBounds>(lua, "SetWindowBounds");
        setFunction<getArmorRating>(lua, "GetArmorRating");
        setFunction<resolveIcon>(lua, "ResolveIcon");
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "InventoryViewService");
    }

    namespace
    {
        MWGui::WindowManager& windows()
        {
            return static_cast<MWGui::WindowManager&>(*MWBase::Environment::get().getWindowManager());
        }

        int enable(lua_State* lua)
        {
            auto& ui = *static_cast<UiRuntime*>(lua_touserdata(lua, lua_upvalueindex(1)));
            ui.mInventoryEnabled = true;
            return 0;
        }

        int getMode(lua_State* lua)
        {
            auto& ui = *static_cast<UiRuntime*>(lua_touserdata(lua, lua_upvalueindex(1)));
            const auto& manager = windows();
            const bool requested = std::exchange(ui.mInventoryRequested, false);
            if (!manager.isAllowed(MWGui::GW_ALL))
                lua_pushliteral(lua, "Disabled");
            else if (manager.getMode() == MWGui::GM_Inventory)
                lua_pushliteral(lua, "Inventory");
            else if (manager.isNativeGuiMode())
                lua_pushliteral(lua, "Blocked");
            else if (requested)
                lua_pushliteral(lua, "Requested");
            else
                lua_pushliteral(lua, "None");
            return 1;
        }

        int close(lua_State*)
        {
            if (windows().getMode() == MWGui::GM_Inventory)
                windows().popGuiMode();
            return 0;
        }

        struct Panel
        {
            MWGui::GuiWindow flag;
            Settings::SettingValue<bool>& pinned;
        };

        Panel panel(lua_State* lua, int index)
        {
            const auto name = lua_isnoneornil(lua, index) ? std::string_view("Inventory") : checkString(lua, index);
            auto& settings = Settings::windows();
            if (name == "Stats")
                return { MWGui::GW_Stats, settings.mStatsPin };
            if (name == "Magic")
                return { MWGui::GW_Magic, settings.mSpellsPin };
            if (name == "Map")
                return { MWGui::GW_Map, settings.mMapPin };
            if (name == "Inventory")
                return { MWGui::GW_Inventory, settings.mInventoryPin };
            throw std::invalid_argument("Unknown panel");
        }

        int isAllowed(lua_State* lua)
        {
            lua_pushboolean(lua, windows().isAllowed(panel(lua, 2).flag));
            return 1;
        }

        int isForcedHidden(lua_State* lua)
        {
            lua_pushboolean(lua, windows().panelForcedHidden(panel(lua, 2).flag));
            return 1;
        }

        int toggleVisible(lua_State* lua)
        {
            windows().toggleVisible(panel(lua, 2).flag);
            return 0;
        }

        int isVisible(lua_State* lua)
        {
            lua_pushboolean(lua, windows().panelVisible(panel(lua, 2).flag));
            return 1;
        }

        int isPinned(lua_State* lua)
        {
            lua_pushboolean(lua, panel(lua, 2).pinned.get());
            return 1;
        }

        int setPinned(lua_State* lua)
        {
            panel(lua, 3).pinned.set(checkBoolean(lua, 2));
            return 0;
        }

        MWGui::WindowSettingValues windowSettings(std::string_view name)
        {
            if (name == "Stats")
                return MWGui::makeStatsWindowSettingValues();
            if (name == "Magic")
                return MWGui::makeSpellsWindowSettingValues();
            if (name == "Map")
                return MWGui::makeMapWindowSettingValues();
            if (name == "Inventory")
                return MWGui::makeInventoryWindowSettingValues();
            if (name == "InventoryContainer")
                return MWGui::makeInventoryContainerWindowSettingValues();
            if (name == "Container")
                return MWGui::makeContainerWindowSettingValues();
            if (name == "Dialogue")
                return MWGui::makeDialogueWindowSettingValues();
            throw std::invalid_argument("Unknown window layout");
        }

        int toggleMaximized(lua_State* lua)
        {
            auto& flag = windowSettings(checkString(lua, 2)).mIsMaximized;
            flag.set(!flag.get());
            return 0;
        }

        int getWindowBounds(lua_State* lua)
        {
            const auto settings = windowSettings(checkString(lua, 2));
            const auto& rect = settings.mIsMaximized.get() ? settings.mMaximized : settings.mRegular;
            lua_pushnumber(lua, rect.mX.get());
            lua_pushnumber(lua, rect.mY.get());
            lua_pushnumber(lua, rect.mW.get());
            lua_pushnumber(lua, rect.mH.get());
            return 4;
        }

        int setWindowBounds(lua_State* lua)
        {
            const auto settings = windowSettings(checkString(lua, 2));
            const auto& rect = settings.mIsMaximized.get() ? settings.mMaximized : settings.mRegular;
            const double x = checkNumber(lua, 3);
            const double y = checkNumber(lua, 4);
            const double width = checkNumber(lua, 5);
            const double height = checkNumber(lua, 6);
            if (!(x >= 0 && y >= 0 && width > 0 && height > 0 && x + width <= 1.000001 && y + height <= 1.000001))
                throw std::invalid_argument("Expected window bounds within the viewport");
            rect.mX.set(static_cast<float>(x));
            rect.mY.set(static_cast<float>(y));
            rect.mW.set(static_cast<float>(width));
            rect.mH.set(static_cast<float>(height));
            return 0;
        }

        int getArmorRating(lua_State* lua)
        {
            const auto player = MWBase::Environment::get().getWorld()->getPlayerPtr();
            lua_pushnumber(lua, player.getClass().getArmorRating(player, false));
            return 1;
        }

        int resolveIcon(lua_State* lua)
        {
            const auto& env = MWBase::Environment::get();
            const auto& vfs = *env.getResourceSystem()->getVFS();
            const VFS::Path::Normalized icon(checkString(lua, 2));
            auto path = Misc::ResourceHelpers::correctIconPath(icon, vfs);
            if (!vfs.exists(path))
                path = Misc::ResourceHelpers::correctIconPath(VFS::Path::NormalizedView("default icon.tga"), vfs);
            pushString(lua, path.value());
            return 1;
        }
    }
}
