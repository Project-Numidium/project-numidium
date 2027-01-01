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
        float mSeconds = 0;
        std::string mReverseSequence;
        float mReverseSeconds = 0;
        std::multimap<float, std::string> mEvents, mReverseEvents;
    };

    // The catalog selects trusted policy even without a user CLIENT entry.
    struct SessionRules
    {
        std::string mPath;
        std::string mSource;
        std::string mScenario;
        std::string mObjectNamespace;
        std::string mObjectViews;
        bool mUseOBScript = false;
        std::string mActorModels;
        std::string mInventory;
        std::map<std::string, Mechanism> mechanisms() const;
        void pushFunction(lua_State* lua, const char* name) const;
    };

    const SessionRules* sessionRulesFor(ESM::GameFormat format);
    const SessionRules* sessionRules(const std::shared_ptr<const RecordCatalog>& records);
}

#endif
