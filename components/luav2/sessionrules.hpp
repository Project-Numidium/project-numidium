#ifndef NUMIDIUM_COMPONENTS_LUAV2_SESSIONRULES_HPP
#define NUMIDIUM_COMPONENTS_LUAV2_SESSIONRULES_HPP

#include <memory>
#include <string_view>

#include <components/esm/gameformat.hpp>

struct lua_State;

namespace LuaV2
{
    class RecordCatalog;

    // Trusted policy belongs to the selected catalog. Replicas and prediction can use it
    // even when the content list contains no user CLIENT entry.
    struct SessionRules
    {
        const char* mPath;
        std::string_view mSource;
        void pushFunction(lua_State* lua, const char* name) const;
    };

    const SessionRules* sessionRulesFor(ESM::GameFormat format);
    const SessionRules* sessionRules(const std::shared_ptr<const RecordCatalog>& records);
}

#endif
