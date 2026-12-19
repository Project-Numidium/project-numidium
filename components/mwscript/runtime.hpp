#pragma once

#include <optional>
#include <set>
#include "catalog.hpp"
#include <components/esm/refid.hpp>

#include <components/compiler/context.hpp>
#include <components/compiler/extensions.hpp>
#include <components/compiler/locals.hpp>
#include <components/interpreter/interpreter.hpp>
#include <components/interpreter/program.hpp>
#include <components/luav2/worldbindings.hpp>

namespace ESM { struct DialogueCondition; }

namespace MWScriptServer
{
    using LuaV2::ObjectPtr;
    using LuaV2::Attributes;

    std::string lower(std::string_view id);
    std::string recordId(const ObjectPtr& object);

    struct Script
    {
        Compiler::Locals mLocals;
        Interpreter::Program mCode;
        bool mFailed = false;
    };

    struct Opcode
    {
        std::string mName;
        std::string mArguments;
        char mReturn;
        bool mExplicit;
    };

    struct Invocation;
    class Runtime final : public Compiler::Context
    {
    public:
        Runtime(const Catalog& catalog, LuaV2::WorldBindings& view, LuaV2::Runtime& vm, bool singlePlayer);
        ~Runtime() override;

        void globalsFor(const ObjectPtr& player, bool world);
        bool matches(const ObjectPtr& player, const ObjectPtr& owner, const ESM::DialogueCondition& condition,
            std::optional<int> random100 = {});
        std::string formatDialogue(const ObjectPtr& player, const ObjectPtr& owner, const std::string& text);
        bool result(const ObjectPtr& player, const ObjectPtr& owner, const std::string& source);
        void pickedUp(const ObjectPtr& player, const ObjectPtr& owner);
        void joined(const ObjectPtr& player);
        void step(double seconds);
        bool activate(const ObjectPtr& player, const ObjectPtr& owner);
        void respond(const ObjectPtr& player, const LuaV2::InteractionChoice& response);

        bool canDeclareLocals() const override { return true; }
        char getGlobalType(const std::string& name) const override;
        std::pair<char, bool> getMemberType(const std::string& name, const ESM::RefId& id) const override;
        bool isId(const ESM::RefId& id) const override;

        void installOpcodes();
        void registerService(lua_State* lua);
        void dispatch(Interpreter::Runtime& stack, const Opcode& opcode, unsigned optional);
        void pushContext(lua_State* lua, Invocation& frame);
        ObjectPtr find(const ObjectPtr& player, std::string_view ref) const;
        std::string attachment(const ObjectPtr& object) const;
        std::optional<double> objectLocal(const ObjectPtr& player, const ObjectPtr& owner, const std::string& name,
            std::optional<double> value = {});
        void globalChanged(const std::string& name);
        Attributes& storage(const ObjectPtr& player, std::string_view name, bool global) const;
        void prompt(const ObjectPtr& player, std::string type, std::string text, std::vector<std::string> options,
            std::string speaker = {});
        bool run(const std::string& name, const ObjectPtr& player, const ObjectPtr& owner, bool activation = false);

        const Catalog& mCatalog;
        LuaV2::WorldBindings& mView;
        LuaV2::World& mWorld;
        bool mPrivate;
        ObjectPtr mClock;
        Invocation* mActive = nullptr;
        double mSeconds = 0;
        std::map<std::string, LuaUtil::Binding::RegistryRef> mHandlers;
        std::map<std::string, std::string> mAliases;
        std::map<std::string, char> mReturns;
        std::map<std::string, std::string> mScriptScopes;
        std::set<std::string> mObservedGlobals;
        std::map<std::string, std::string> mGlobalScopes;
        mutable std::map<std::string, Attributes> mTemporary;
        std::uint32_t mRevision = 0;
        std::uint64_t mGeneration = 0;
        std::set<std::string> mUnsupported;
        Interpreter::Interpreter mInterpreter;

    private:
        const Script& compile(const std::string& name);
        Compiler::Extensions mExtensions;
        mutable std::map<std::string, Compiler::Locals> mDeclarations;
        std::map<std::string, Script> mPrograms;
        std::map<std::pair<std::string, std::string>, Script> mResults;
        std::map<std::pair<int, int>, std::string> mOperations;
        std::set<std::string> mDisabled;
    };
}
