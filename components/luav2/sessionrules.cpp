#include "sessionrules.hpp"

#include "recordcatalog.hpp"

#include <stdexcept>

#include <components/lua/binding.hpp>
#include <luav2/sessiondata.hpp>

namespace LuaV2
{
    const SessionRules* sessionRulesFor(ESM::GameFormat format)
    {
        switch (format)
        {
            case ESM::GameFormat::TES3:
                return nullptr; // Existing TES3 service modules.
            case ESM::GameFormat::TES4:
                return &sOblivionSession;
            default:
                throw std::runtime_error("No session rules for the selected game format");
        }
    }

    const SessionRules* sessionRules(const std::shared_ptr<const RecordCatalog>& records)
    {
        return records ? records->sessionRules() : nullptr;
    }

    void SessionRules::pushFunction(lua_State* lua, const char* name) const
    {
        LuaUtil::Binding::loadText(lua, mSource, mPath);
        LuaUtil::Binding::call(lua, 0, 1);
        lua_getfield(lua, -1, name);
        lua_remove(lua, -2);
        if (!lua_isfunction(lua, -1))
            throw std::runtime_error(std::string(mPath) + " is missing " + name);
    }
}
