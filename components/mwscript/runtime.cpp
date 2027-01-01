#include "runtime.hpp"

#include <components/compiler/extensions0.hpp>
#include <components/compiler/fileparser.hpp>
#include <components/compiler/quickfileparser.hpp>
#include <components/compiler/scanner.hpp>
#include <components/compiler/scriptparser.hpp>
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
        const auto playerFor = [this](const ObjectPtr& actor) {
            const auto player = mWorld.find("player:" + std::to_string(actor->mState.mNetworkId));
            return player && player->mState.mActor == actor->mState.mId ? player : nullptr;
        };
        mWorld.mInterceptPickup = [this, playerFor](const ObjectPtr& actor, const ObjectPtr& item) {
            const auto player = playerFor(actor);
            return !player || activate(player, item);
        };
        mWorld.mAllowAcquisition = [this, playerFor](const auto& actor, const auto& target, LuaV2::InventoryAction action) {
            const auto player = playerFor(actor);
            return player && (action == LuaV2::InventoryAction::Pickup
                || mWorld.allowsActivation(player, target, action == LuaV2::InventoryAction::TakeAll ? "TakeAll" : "Transfer"));
        };
        mWorld.mAfterInventory = [this, playerFor](const auto& actor, const LuaV2::InventoryTransaction& event) {
            if (!event.mAcquired && event.mAction != LuaV2::InventoryAction::Drop)
                return;
            const auto player = playerFor(actor);
            if (!player)
                return;
            for (const auto& entry : event.mItems)
            {
                const auto item = mWorld.find(entry.mItem);
                if (!item || !item->mState.mStack || item->mState.mStack->mLegacy.mScript.empty())
                    continue;
                if (event.mAction == LuaV2::InventoryAction::Drop)
                    objectLocal(player, item, "onpcdrop", 1.);
                else
                    pickedUp(player, item);
            }
        };
        mWorld.mScriptResponse = [this](const auto& player, const auto& response) { respond(player, response); };
    }

    void Runtime::globalChanged(const std::string& name)
    {
        // Morrowind's main script rerolls Random100 every tick. In private games
        // persist it at the next simulation checkpoint, but still notify observers.
        if (!mPrivate || name != "random100")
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
        mWorld.mInterceptPickup = {};
        mWorld.mAllowAcquisition = {};
        mWorld.mAfterInventory = {};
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
