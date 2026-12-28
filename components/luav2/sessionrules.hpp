#ifndef NUMIDIUM_COMPONENTS_LUAV2_SESSIONRULES_HPP
#define NUMIDIUM_COMPONENTS_LUAV2_SESSIONRULES_HPP

#include <map>
#include <memory>
#include <string>
#include <string_view>

#include <components/esm/gameformat.hpp>

struct lua_State;

namespace LuaV2
{
    class RecordCatalog;

    struct Mechanism
    {
        std::string mSequence;
        std::string mLinked;
        float mSeconds;
    };

    // The catalog selects trusted policy even without a user CLIENT entry.
    struct SessionRules
    {
        const char* mPath;
        std::string_view mSource;
        std::string_view mScenario;
        std::string_view mActorModels;
        std::map<std::string, Mechanism> mechanisms() const;
        void pushFunction(lua_State* lua, const char* name) const;
    };

    const SessionRules* sessionRulesFor(ESM::GameFormat format);
    const SessionRules* sessionRules(const std::shared_ptr<const RecordCatalog>& records);
}

#endif
