#include "sessionrules.hpp"

#include "bundle.hpp"
#include "recordcatalog.hpp"
#include "runtime.hpp"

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

    std::map<std::string, Mechanism> SessionRules::mechanisms() const
    {
        std::map<std::string, Mechanism> result;
        Runtime runtime(Role::Server, std::make_shared<Bundle>());
        runtime.withState([&](lua_State* lua) {
            using namespace LuaUtil::Binding;
            pushFunction(lua, "Mechanisms");
            call(lua, 0, 1);
            if (!lua_istable(lua, -1))
                throw std::invalid_argument("Expected mechanism definitions");
            lua_pushnil(lua);
            while (lua_next(lua, -2))
            {
                const std::string key(checkString(lua, -2));
                if (!lua_istable(lua, -1))
                    throw std::invalid_argument("Invalid mechanism " + key);
                auto& entry = result[key];
                lua_rawgetfield(lua, -1, "Sequence");
                entry.mSequence = checkString(lua, -1);
                lua_pop(lua, 1);
                lua_rawgetfield(lua, -1, "Seconds");
                entry.mSeconds = static_cast<float>(checkNumber(lua, -1));
                if (!(entry.mSeconds > 0 && entry.mSeconds <= 60))
                    throw std::invalid_argument("Invalid mechanism duration");
                lua_pop(lua, 1);
                lua_rawgetfield(lua, -1, "Linked");
                if (!lua_isnil(lua, -1))
                    entry.mLinked = checkString(lua, -1);
                lua_pop(lua, 2);
            }
        });
        return result;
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
