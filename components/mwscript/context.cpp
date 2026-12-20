#include "context.hpp"

#include <components/debug/debuglog.hpp>
#include <components/luav2/call.hpp>

#include <cmath>
#include <limits>

namespace MWScriptServer
{
    namespace
    {
        double readNumber(const Attributes& variables, const std::string& key, double fallback = 0)
        {
            auto it = variables.find(key);
            return it == variables.end() ? fallback : std::get<double>(it->second);
        }

        std::string_view text(const Attributes& variables, std::string_view key)
        {
            auto it = variables.find(key);
            if (it == variables.end() || !std::holds_alternative<std::string>(it->second))
                return {};
            return std::get<std::string>(it->second);
        }

        std::string prefix(const std::string& name, const ObjectPtr& owner)
        {
            return owner ? "object/" + owner->mState.mId + "/" + name + "/" : "global/" + name + "/";
        }
    }

    std::optional<double> Runtime::objectLocal(
        const ObjectPtr& player, const ObjectPtr& owner, const std::string& name, std::optional<double> value)
    {
        const auto script = attachment(owner);
        if (script.empty())
            return {};
        const auto type = getMemberType(name, ESM::RefId::stringRefId(script)).first;
        if (type == ' ')
            return {};

        auto& variables = storage(player, script, false);
        const auto key = prefix(script, owner) + lower(name);
        const double current = readNumber(variables, key);
        if (!value)
            return current;

        const double number = *value;
        if (!std::isfinite(number) || std::abs(number) > std::numeric_limits<float>::max()
            || (type != 'f' && (std::trunc(number) != number || number < INT32_MIN || number > INT32_MAX))
            || (type == 's' && (number < INT16_MIN || number > INT16_MAX)))
            throw std::invalid_argument("Value out of range for MWScript local " + name);
        const double stored = type == 'f' ? static_cast<float>(number) : number;
        if (current != stored)
        {
            variables[key] = stored;
            mWorld.mSimulationDirty = true;
        }
        return stored;
    }

    Invocation::Invocation(Runtime& engine, const Script& program, const std::string& script,
        const ObjectPtr& player, const ObjectPtr& owner, bool activation)
        : mEngine(engine)
        , mProgram(program)
        , mScript(script)
        , mPlayer(player)
        , mOwner(owner)
        , mTarget(owner)
        , mActor(player ? engine.mWorld.find(player->mState.mActor) : nullptr)
        , mPrefix(prefix(script, owner))
        , mVariables(engine.storage(player, script, false))
        , mActivation(activation)
    {
    }

    std::string Invocation::localKey(char type, int index) const
    {
        return mPrefix + lower(mProgram.mLocals.get(type).at(index));
    }

    double Invocation::global(std::string_view name) const
    {
        const auto key = lower(name);
        const auto& values = mEngine.storage(mPlayer, key, true);
        const auto initial = mEngine.mCatalog.mGlobals.find(key);
        return readNumber(values, "var/" + key, initial == mEngine.mCatalog.mGlobals.end() ? 0 : initial->second.mValue);
    }

    void Invocation::setGlobal(std::string_view name, double value)
    {
        const auto key = lower(name);
        if (global(key) != value)
        {
            mEngine.storage(mPlayer, key, true)["var/" + key] = value;
            mEngine.globalChanged(key);
        }
    }

    double Invocation::member(const ESM::RefId& id, std::string_view name, bool global) const
    {
        const auto owner = global ? nullptr : mEngine.find(mPlayer, id.serializeText());
        const auto script = global ? lower(id.serializeText()) : mEngine.attachment(owner);
        if (script.empty())
            throw std::runtime_error("Cannot resolve variable on " + id.serializeText());
        return readNumber(mEngine.storage(mPlayer, script, false), prefix(script, owner) + lower(name));
    }

    void Invocation::setMember(const ESM::RefId& id, std::string_view name, bool global, double value)
    {
        const auto owner = global ? nullptr : mEngine.find(mPlayer, id.serializeText());
        const auto script = global ? lower(id.serializeText()) : mEngine.attachment(owner);
        if (script.empty())
            throw std::runtime_error("Cannot resolve variable on " + id.serializeText());
        mEngine.storage(mPlayer, script, false)[prefix(script, owner) + lower(name)] = value;
        mEngine.mWorld.mSimulationDirty = true;
    }

    ESM::RefId Invocation::getTarget() const
    {
        return ESM::RefId::stringRefId(recordId(mOwner));
    }

    void Invocation::messageBox(std::string_view message, const std::vector<std::string>& buttons)
    {
        mEngine.prompt(mPlayer, "Message", std::string(message), buttons);
    }

    void Invocation::report(const std::string& message)
    {
        Log(Debug::Info) << "MWScript " << mScript << ": " << message;
    }

    std::vector<std::string> Invocation::getGlobals() const
    {
        std::vector<std::string> names;
        for (const auto& [name, value] : mEngine.mCatalog.mGlobals)
            names.push_back(name);
        return names;
    }

    char Invocation::getGlobalType(std::string_view name) const
    {
        return mEngine.getGlobalType(std::string(name));
    }

    std::string Invocation::getActionBinding(std::string_view action) const
    {
        return "^" + std::string(action);
    }

    std::string_view Invocation::profile(std::string_view name) const
    {
        return mActor ? text(mActor->mMechanics["MWProfile"], name) : std::string_view{};
    }

    std::string_view Invocation::getPCName() const
    {
        auto name = profile("Name");
        return name.empty() && mPlayer ? std::string_view(mPlayer->mState.mName) : name;
    }

    std::string_view Invocation::getCurrentCellName() const
    {
        return mActor ? std::string_view(mActor->mState.mParent).substr(5) : std::string_view{};
    }

    std::string_view Invocation::getActorName() const
    {
        return mOwner ? std::string_view(mOwner->mState.mName) : std::string_view{};
    }

    int Invocation::getPCBounty() const
    {
        return mActor ? static_cast<int>(readNumber(mActor->mState.mAttributes, "Bounty")) : 0;
    }

    std::string_view Invocation::getNPCRace() const
    {
        if (mOwner && mOwner->mState.mMorrowind)
            return mOwner->mState.mMorrowind->mRace;
        return {};
    }

    std::string_view Invocation::getNPCClass() const
    {
        if (mOwner && mOwner->mState.mMorrowind)
            return mOwner->mState.mMorrowind->mClass;
        return {};
    }

    std::string_view Invocation::factionName(std::string_view key) const
    {
        if (!mOwner || !mOwner->mState.mMorrowind)
            return {};

        // Resolve the speaker and listener together once per text expansion.
        if (!mFactionNames)
        {
            auto& names = mFactionNames.emplace();
            auto& resolve = mEngine.mFactionNames;
            LuaV2::runProtected(resolve.state(), [&](lua_State* lua) {
                resolve.push(lua);
                mEngine.mView.push(lua, mActor);
                mEngine.mView.push(lua, mOwner);
                LuaUtil::Binding::call(lua, 2, 1);
                for (const char* field : { "Faction", "Rank", "PlayerRank", "NextRank" })
                {
                    lua_getfield(lua, -1, field);
                    if (lua_isstring(lua, -1))
                        names[field] = std::string(LuaUtil::Binding::checkString(lua, -1));
                    lua_pop(lua, 1);
                }
            });
        }
        return text(*mFactionNames, key);
    }

    std::string_view Invocation::getNPCFaction() const
    {
        return factionName("Faction");
    }

    std::string_view Invocation::getNPCRank() const
    {
        return factionName("Rank");
    }

    std::string_view Invocation::getPCRace() const
    {
        return profile("Race");
    }

    std::string_view Invocation::getPCClass() const
    {
        return profile("Class");
    }

    std::string_view Invocation::getPCRank() const
    {
        return factionName("PlayerRank");
    }

    std::string_view Invocation::getPCNextRank() const
    {
        return factionName("NextRank");
    }

    int Invocation::getLocalShort(int index) const
    {
        return static_cast<int>(readNumber(mVariables, localKey('s', index)));
    }

    void Invocation::setLocalShort(int index, int value)
    {
        if (getLocalShort(index) != value)
        {
            mVariables[localKey('s', index)] = double(static_cast<std::int16_t>(value));
            mEngine.mWorld.mSimulationDirty = true;
        }
    }

    int Invocation::getGlobalShort(std::string_view name) const
    {
        return static_cast<int>(global(name));
    }

    void Invocation::setGlobalShort(std::string_view name, int value)
    {
        setGlobal(name, static_cast<std::int16_t>(value));
    }

    int Invocation::getMemberShort(ESM::RefId id, std::string_view name, bool global) const
    {
        return static_cast<int>(member(id, name, global));
    }

    void Invocation::setMemberShort(ESM::RefId id, std::string_view name, int value, bool global)
    {
        setMember(id, name, global, static_cast<std::int16_t>(value));
    }

    int Invocation::getLocalLong(int index) const
    {
        return static_cast<int>(readNumber(mVariables, localKey('l', index)));
    }

    void Invocation::setLocalLong(int index, int value)
    {
        if (getLocalLong(index) != value)
        {
            mVariables[localKey('l', index)] = double(value);
            mEngine.mWorld.mSimulationDirty = true;
        }
    }

    int Invocation::getGlobalLong(std::string_view name) const
    {
        return static_cast<int>(global(name));
    }

    void Invocation::setGlobalLong(std::string_view name, int value)
    {
        setGlobal(name, value);
    }

    int Invocation::getMemberLong(ESM::RefId id, std::string_view name, bool global) const
    {
        return static_cast<int>(member(id, name, global));
    }

    void Invocation::setMemberLong(ESM::RefId id, std::string_view name, int value, bool global)
    {
        setMember(id, name, global, value);
    }

    float Invocation::getLocalFloat(int index) const
    {
        return static_cast<float>(readNumber(mVariables, localKey('f', index)));
    }

    void Invocation::setLocalFloat(int index, float value)
    {
        if (getLocalFloat(index) != value)
        {
            mVariables[localKey('f', index)] = double(value);
            mEngine.mWorld.mSimulationDirty = true;
        }
    }

    float Invocation::getGlobalFloat(std::string_view name) const
    {
        return static_cast<float>(global(name));
    }

    void Invocation::setGlobalFloat(std::string_view name, float value)
    {
        setGlobal(name, value);
    }

    float Invocation::getMemberFloat(ESM::RefId id, std::string_view name, bool global) const
    {
        return static_cast<float>(member(id, name, global));
    }

    void Invocation::setMemberFloat(ESM::RefId id, std::string_view name, float value, bool global)
    {
        setMember(id, name, global, value);
    }
}
