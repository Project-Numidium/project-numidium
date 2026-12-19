#include "runtime.hpp"

#include <components/compiler/extensions0.hpp>
#include <components/compiler/fileparser.hpp>
#include <components/compiler/quickfileparser.hpp>
#include <components/compiler/scanner.hpp>
#include <components/compiler/scriptparser.hpp>
#include <components/esm3/dialoguecondition.hpp>
#include <components/interpreter/defines.hpp>
#include "context.hpp"
#include <components/compiler/streamerrorhandler.hpp>
#include <components/debug/debuglog.hpp>
#include <components/misc/strings/algorithm.hpp>

#include <cmath>
#include <sstream>

namespace MWScriptServer
{
    std::string lower(std::string_view id)
    {
        return Misc::StringUtils::lowerCase(id);
    }

    std::string recordId(const ObjectPtr& object)
    {
        if (!object)
            return {};
        std::string_view id = object->mState.mRecord;
        if (id.starts_with("record:"))
            id.remove_prefix(7);
        return lower(id);
    }

    Runtime::Runtime(const Catalog& catalog, LuaV2::WorldBindings& view, LuaV2::Runtime& vm, bool singlePlayer)
        : mCatalog(catalog)
        , mView(view)
        , mWorld(view.world())
        , mPrivate(singlePlayer)
        , mClock(mWorld.find("simulation"))
    {
        Compiler::registerExtensions(mExtensions);
        setExtensions(&mExtensions);
        installOpcodes();
        vm.registerService(LuaV2::Role::Server, "MWScriptService", [&](lua_State* lua) { registerService(lua); });
        mWorld.mReadGlobal = [this](const ObjectPtr& player, const std::string& name) {
            const auto key = lower(name);
            const auto it = mCatalog.mGlobals.find(key);
            if (it == mCatalog.mGlobals.end())
                return 0.;
            mObservedGlobals.insert(key);
            const auto& values = storage(player, key, true);
            const auto saved = values.find("var/" + key);
            return saved == values.end() ? double(it->second.mValue) : std::get<double>(saved->second);
        };
        mWorld.mScriptActivation = [this](const auto& player, const auto& owner) { return activate(player, owner); };
        mWorld.mScriptPickup = [this](const auto& player, const auto& item) { pickedUp(player, item); };
        mWorld.mScriptDrop = [this](const auto& player, const auto& item) {
            objectLocal(player, item, "onpcdrop", 1.);
        };
        mWorld.mScriptResponse = [this](const auto& player, const auto& response) { respond(player, response); };
    }

    void Runtime::globalChanged(const std::string& name)
    {
        mWorld.mSimulationDirty = true;
        if (!mObservedGlobals.contains(name))
            return;
        for (const auto& [id, node] : mWorld.objects())
        {
            const auto it = node->mState.mAttributes.find("OwnerGlobal");
            if (it != node->mState.mAttributes.end())
                if (const auto* key = std::get_if<std::string>(&it->second); key && lower(*key) == name)
                    mWorld.refresh(id);
        }
    }

    Runtime::~Runtime()
    {
        mWorld.mReadGlobal = {};
        mWorld.mScriptActivation = {};
        mWorld.mScriptResponse = {};
        mWorld.mScriptPickup = {};
        mWorld.mScriptDrop = {};
    }

    char Runtime::getGlobalType(const std::string& name) const
    {
        auto it = mCatalog.mGlobals.find(lower(name));
        return it == mCatalog.mGlobals.end() ? ' ' : it->second.mType;
    }

    bool Runtime::isId(const ESM::RefId& id) const
    {
        const auto key = lower(id.serializeText());
        return key == "player" || mCatalog.mScripts.contains(key) || mCatalog.mAttachments.contains(key)
            || mCatalog.mRecords.contains(key);
    }

    std::pair<char, bool> Runtime::getMemberType(const std::string& name, const ESM::RefId& id) const
    {
        auto key = lower(id.serializeText());
        const bool reference = !mCatalog.mScripts.contains(key);
        if (reference)
        {
            auto it = mCatalog.mAttachments.find(key);
            if (it == mCatalog.mAttachments.end())
                return { ' ', true };
            key = it->second;
        }
        const auto source = mCatalog.mScripts.find(key);
        if (source == mCatalog.mScripts.end())
            return { ' ', reference };
        auto [it, added] = mDeclarations.try_emplace(key);
        if (added)
        {
            Compiler::StreamErrorHandler errors;
            Compiler::QuickFileParser parser(errors, *this, it->second);
            std::istringstream input(source->second);
            Compiler::Scanner scanner(errors, input, &mExtensions);
            scanner.scan(parser);
        }
        return { it->second.getType(lower(name)), reference };
    }

    const Script& Runtime::compile(const std::string& name)
    {
        auto [it, added] = mPrograms.try_emplace(name);
        auto& script = it->second;
        if (!added)
            return script;

        script.mFailed = true;
        Compiler::StreamErrorHandler errors;
        errors.setContext(name);
        std::istringstream input(mCatalog.mScripts.at(name));
        Compiler::FileParser parser(errors, *this);
        Compiler::Scanner scanner(errors, input, &mExtensions);
        scanner.scan(parser);
        if (!errors.isGood())
            throw std::runtime_error("MWScript compilation failed");
        script.mLocals = parser.getLocals();
        script.mCode = parser.getProgram();
        script.mFailed = false;
        return script;
    }

    bool Runtime::matches(const ObjectPtr& player, const ObjectPtr& owner, const ESM::DialogueCondition& condition,
        std::optional<int> random100)
    {
        using C = ESM::DialogueCondition;
        if (!player || !owner)
            return false;
        const auto id = lower(condition.mVariable);
        const auto actor = mWorld.find(player->mState.mActor);
        double actual = 0;
        switch (condition.mFunction)
        {
            case C::Function_Health_Percent:
            case C::Function_PcHealthPercent:
            {
                const auto& subject = condition.mFunction == C::Function_Health_Percent ? owner : actor;
                if (!subject)
                    return false;
                const auto& attrs = subject->mState.mAttributes;
                if (!attrs.contains("Health") || !attrs.contains("MaxHealth"))
                    return false;
                const auto maximum = std::get<double>(attrs.at("MaxHealth"));
                actual = maximum > 0 ? std::trunc(100 * std::get<double>(attrs.at("Health")) / maximum) : 0;
                break;
            }
            case C::Function_CreatureTarget:
            {
                const auto& attrs = owner->mState.mAttributes;
                if (const auto it = attrs.find("CombatTarget"); it != attrs.end())
                {
                    const auto target = mWorld.find(std::get<std::string>(it->second));
                    actual = target && target->mState.mKind == LuaV2::Kind::Creature;
                }
                break;
            }
            case C::Function_SameRace:
                if (!actor || !owner->mState.mMorrowind || !actor->mState.mMorrowind)
                    return false;
                actual = lower(owner->mState.mMorrowind->mRace) == lower(actor->mState.mMorrowind->mRace);
                break;
            case C::Function_PcGender:
            {
                const auto profile = actor->mMechanics.find("MWProfile");
                actual = profile != actor->mMechanics.end() && profile->second.contains("Female")
                    && profile->second.at("Female") == LuaV2::Value(true);
                break;
            }
            case C::Function_NotClass:
                actual = owner->mState.mMorrowind && lower(owner->mState.mMorrowind->mClass) != id;
                break;
            case C::Function_PcCrimeLevel:
                if (const auto it = actor->mState.mAttributes.find("Bounty"); it != actor->mState.mAttributes.end())
                    actual = std::get<double>(it->second);
                break;
            case C::Function_Alarmed:
                actual = owner->mPrivate.contains("Pursuing") && owner->mPrivate.at("Pursuing") == LuaV2::Value(actor->mState.mId);
                break;
            case C::Function_Choice:
                if (!actor->mPrivate.contains("DialogueChoice"))
                    return false;
                actual = std::get<double>(actor->mPrivate.at("DialogueChoice"));
                break;
            case C::Function_PcExpelled:
            {
                const auto& expelled = actor->mMechanics["Expelled"];
                actual = owner->mState.mMorrowind && expelled.contains(lower(owner->mState.mMorrowind->mFaction));
                break;
            }
            case C::Function_Journal:
            {
                const auto& journal = actor->mMechanics["MWJournal"];
                if (auto it = journal.find(id); it != journal.end())
                    actual = std::get<double>(it->second);
                break;
            }
            case C::Function_Global:
            {
                // A single voice selection shares one roll without changing the player's saved globals.
                if (random100 && id == "random100")
                {
                    actual = *random100;
                    break;
                }
                if (!mCatalog.mGlobals.contains(id))
                    return false;
                const auto& values = storage(player, id, true);
                const auto it = values.find("var/" + id);
                actual = it == values.end() ? mCatalog.mGlobals.at(id).mValue : std::get<double>(it->second);
                break;
            }
            case C::Function_Local:
            {
                const auto script = attachment(owner);
                if (script.empty() || !mCatalog.mScripts.contains(script)
                    || compile(script).mLocals.getType(id) == ' ')
                    return false;
                const auto& values = storage(player, script, false);
                const auto it = values.find("object/" + owner->mState.mId + "/" + script + "/" + id);
                if (it != values.end())
                    actual = std::get<double>(it->second);
                break;
            }
            case C::Function_Item:
            {
                const auto bag = "inventory:" + actor->mState.mId;
                for (const auto& [key, node] : mWorld.objects())
                    if (node->mState.mParent == bag && node->mState.mStack && recordId(node) == id)
                        actual += node->mState.mStack->mCount;
                break;
            }
            default:
                return false;
        }
        const auto limit = std::visit([](auto value) { return double(value); }, condition.mValue);
        switch (condition.mComparison)
        {
            case C::Comp_Eq: return actual == limit;
            case C::Comp_Ne: return actual != limit;
            case C::Comp_Gt: return actual > limit;
            case C::Comp_Ge: return actual >= limit;
            case C::Comp_Ls: return actual < limit;
            case C::Comp_Le: return actual <= limit;
            default: return false;
        }
    }

    std::string Runtime::formatDialogue(const ObjectPtr& player, const ObjectPtr& owner, const std::string& text)
    {
        const auto name = attachment(owner);
        const Script empty;
        Invocation frame(*this, empty, name, player, owner, false);
        return Interpreter::fixDefinesDialog(text, frame);
    }

    bool Runtime::result(const ObjectPtr& player, const ObjectPtr& owner, const std::string& source)
    {
        if (!player || !owner || mActive)
            return false;
        const auto name = attachment(owner);
        try
        {
            auto [it, inserted] = mResults.try_emplace(std::pair{ name, source });
            auto& script = it->second;
            if (inserted)
            {
                script.mFailed = true;
                if (!name.empty())
                    script.mLocals = compile(name).mLocals;
                Compiler::StreamErrorHandler errors;
                errors.setContext(recordId(owner));
                std::istringstream input(source + "\n");
                Compiler::ScriptParser parser(errors, *this, script.mLocals, false);
                Compiler::Scanner scanner(errors, input, &mExtensions);
                scanner.scan(parser);
                if (!errors.isGood())
                    throw std::runtime_error("Could not compile dialogue result");
                script.mCode = parser.getProgram();
                // Reject unsupported results before an earlier command can grant a reward.
                for (auto instruction : script.mCode.mInstructions)
                {
                    const auto segment = instruction >> 26;
                    if (segment != 0x30 && segment != 0x32)
                        continue;
                    const auto op = segment == 0x30 ? (instruction >> 8) & 0x3ffff : instruction & 0x3ffffff;
                    const auto handler = mOperations.find({ segment == 0x30 ? 3 : 5, int(op) });
                    if (handler != mOperations.end() && !mHandlers.contains(handler->second))
                        throw std::runtime_error("Unhandled dialogue operation " + handler->second);
                }
                script.mFailed = false;
            }
            if (script.mFailed)
                return false;
            Invocation frame(*this, script, name, player, owner, false);
            mActive = &frame;
            mInterpreter.run(script.mCode, frame, 20000);
            mActive = nullptr;
            return true;
        }
        catch (const std::exception& error)
        {
            mActive = nullptr;
            if (mUnsupported.insert(recordId(owner) + "/" + error.what()).second)
                Log(Debug::Warning) << "SERVER MWScript dialogue " << recordId(owner) << ": " << error.what();
            return false;
        }
    }
}
