#include "../nativefunction.hpp"

#include "../../mwmechanics/spellutil.hpp"
#include "../../mwworld/class.hpp"

#include "../itemdata.hpp"

#include "types.hpp"

namespace MWLua
{
    void addItemBindings(lua_State* lua, const Context& context)
    {
        {
            // Deprecated. Moved to itemData; should be removed later
            Native::bind(lua, "getEnchantmentCharge", [](const Object& object) -> std::optional<float> {
                float charge = object.ptr().getCellRef().getEnchantmentCharge();
                if (charge == -1)
                    return std::nullopt;
                else
                    return charge;
            });
            Native::bind(lua, "setEnchantmentCharge", [](const GObject& object, std::optional<float> charge) {
                object.ptr().getCellRef().setEnchantmentCharge(charge.value_or(-1));
            });
            Native::bind(lua, "isRestocking",
                [](const Object& object) -> bool { return object.ptr().getCellRef().getCount(false) < 0; });

            Native::bind(lua, "isCarriable",
                [](const Object& object) -> bool { return object.ptr().getClass().isItem(object.ptr()); });
        }
        addItemDataBindings(lua, context);
        pushLevelledItemBindings(lua);
        lua_setfield(lua, -2, "levelledItems");
    }
}
