#include "replicationservice.hpp"

#include "call.hpp"
#include "inventory.hpp"
#include "worldbindings.hpp"

#include <cmath>
#include <stdexcept>

namespace LuaV2
{
    using namespace LuaUtil::Binding;
    using Scope = ReplicationScope;

    namespace
    {
        int setScope(lua_State* lua);
        int setOwner(lua_State* lua);
        int setAudience(lua_State* lua);
        int setVisibleTo(lua_State* lua);
        int setVisibilityRule(lua_State* lua);
        int refreshVisibility(lua_State* lua);
        int setInstance(lua_State* lua);
        int getInstance(lua_State* lua);
        int setVariant(lua_State* lua);
        int getVariantId(lua_State* lua);
        int canInteract(lua_State* lua);
        int getEvent(lua_State* lua);
        int fireServer(lua_State* lua);
        int fireClient(lua_State* lua);
        int fireAllClients(lua_State* lua);

        template <int (*Function)(lua_State*)>
        void method(lua_State* lua, WorldBindings& view, const char* name)
        {
            lua_pushlightuserdata(lua, &view);
            setFunction<Function>(lua, name, 1);
        }
    }

    void registerReplication(Runtime& runtime, WorldBindings& view)
    {
        const bool server = view.world().authority();
        runtime.registerService(server ? Role::Server : Role::Client, "ReplicationService", [&](lua_State* lua) {
            method<getEvent>(lua, view, "GetEvent");
            if (!server)
                return;
            method<getEvent>(lua, view, "CreateEvent");
            method<setScope>(lua, view, "SetScope");
            method<setOwner>(lua, view, "SetOwner");
            method<setAudience>(lua, view, "SetAudience");
            method<setVisibleTo>(lua, view, "SetVisibleTo");
            method<setVisibilityRule>(lua, view, "SetVisibilityRule");
            method<refreshVisibility>(lua, view, "RefreshVisibility");
            method<setInstance>(lua, view, "SetInstance");
            method<getInstance>(lua, view, "GetInstance");
            method<setVariant>(lua, view, "SetVariant");
            method<getVariantId>(lua, view, "GetVariantId");
            method<canInteract>(lua, view, "CanInteract");
            view.mReplicationService = RegistryRef(lua, -1);
        });
    }

    void pushReplicationScopes(lua_State* lua)
    {
        lua_newtable(lua);
        int value = 0;
        for (const char* name : { "Default", "ServerOnly", "Owner", "Spatial", "Global", "Custom" })
        {
            lua_pushinteger(lua, value++);
            lua_setfield(lua, -2, name);
        }
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "ReplicationScope");
    }

    Scope readScope(lua_State* lua, int index)
    {
        const int value = checkInteger(lua, index);
        if (value < 0 || value > static_cast<int>(Scope::Custom))
            throw std::invalid_argument("Invalid replication scope");
        return static_cast<Scope>(value);
    }

    namespace
    {
        WorldBindings& bindings(lua_State* lua)
        {
            return *static_cast<WorldBindings*>(lua_touserdata(lua, lua_upvalueindex(1)));
        }

        ObjectPtr player(lua_State* lua, int index)
        {
            auto result = checkObject(lua, index, bindings(lua));
            if (result->mState.mKind != Kind::Player)
                throw std::invalid_argument("Expected a player");
            return result;
        }

        ObjectPtr subject(lua_State* lua)
        {
            auto& view = bindings(lua);
            auto node = checkObject(lua, 2, view);
            if (view.world().mEvaluating || !view.world().authority())
                throw std::runtime_error("Cannot edit replication during evaluation");
            if (node->mState.mKind == Kind::Player)
                node = view.world().find(node->mState.mActor);
            if (!node || !isA(node->mState.mKind, "WorldObject"))
                throw std::invalid_argument("Expected a world object or a player with an actor");
            return node;
        }

        int setScope(lua_State* lua)
        {
            auto& replication = bindings(lua).world().mReplication;
            const auto scope = readScope(lua, 3);
            replication.edit(subject(lua)).mScope = scope;
            return 0;
        }

        int setOwner(lua_State* lua)
        {
            const auto character = lua_isnoneornil(lua, 3) ? std::string{} : player(lua, 3)->mState.mCharacter;
            bindings(lua).world().mReplication.edit(subject(lua)).mOwner = character;
            return 0;
        }

        int setAudience(lua_State* lua)
        {
            auto& replication = bindings(lua).world().mReplication;
            const auto node = subject(lua);
            std::map<std::string, bool> audience;
            const bool reset = lua_isnoneornil(lua, 3);
            if (!reset)
            {
                luaL_checktype(lua, 3, LUA_TTABLE);
                for (int i = 1; i <= lua_objlen(lua, 3); ++i)
                {
                    lua_rawgeti(lua, 3, i);
                    audience.emplace(player(lua, -1)->mState.mCharacter, true);
                    lua_pop(lua, 1);
                }
            }
            auto& policy = replication.edit(node);
            policy.mScope = reset ? Scope::Default : Scope::Custom;
            policy.mVisibility = std::move(audience);
            return 0;
        }

        int setVisibleTo(lua_State* lua)
        {
            const auto id = player(lua, 3)->mState.mCharacter;
            auto& config = bindings(lua).world().mReplication.edit(subject(lua));
            if (lua_isnoneornil(lua, 4))
                config.mVisibility.erase(id);
            else
                config.mVisibility[id] = checkBoolean(lua, 4);
            return 0;
        }

        int setVisibilityRule(lua_State* lua)
        {
            auto& view = bindings(lua);
            auto& replication = view.world().mReplication;
            const auto node = subject(lua);
            if (lua_isnoneornil(lua, 3))
            {
                replication.setRule(node, {});
                return 0;
            }
            luaL_checktype(lua, 3, LUA_TFUNCTION);
            const auto fn = std::make_shared<RegistryRef>(lua, 3);
            replication.setRule(node, [&view, fn](const ObjectPtr& viewer) {
                bool result = false;
                runProtected(fn->state(), [&](lua_State* state) {
                    fn->push(state);
                    view.push(state, viewer);
                    call(state, 1, 1);
                    result = checkBoolean(state, -1);
                });
                return result;
            });
            return 0;
        }

        int refreshVisibility(lua_State* lua)
        {
            bindings(lua).world().mReplication.refresh(subject(lua));
            return 0;
        }

        int setInstance(lua_State* lua)
        {
            const auto node = subject(lua);
            const auto id = lua_isnoneornil(lua, 3) ? std::string{} : std::string(checkString(lua, 3));
            if (id.size() > 128)
                throw std::invalid_argument("Instance ID exceeds 128 bytes");
            auto& world = bindings(lua).world();
            world.mReplication.edit(node).mInstance = id;
            if (node->mState.mKind == Kind::Actor)
                for (const auto& [key, other] : world.objects())
                    world.refresh(key);
            return 0;
        }

        int getInstance(lua_State* lua)
        {
            auto& view = bindings(lua);
            auto node = checkObject(lua, 2, view);
            if (node->mState.mKind == Kind::Player)
                node = view.world().find(node->mState.mActor);
            const auto* config = node ? view.world().mReplication.policy(node->mState) : nullptr;
            if (!config || config->mInstance.empty())
                return 0;
            pushString(lua, config->mInstance);
            return 1;
        }

        int getVariantId(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto original = checkObject(lua, 2, view);
            const auto recipient = player(lua, 3);
            const auto* config = view.world().mReplication.policy(original->mState);
            if (!config)
                return 0;
            const auto it = config->mVariants.find(recipient->mState.mCharacter);
            if (it == config->mVariants.end())
                return 0;
            pushString(lua, it->second);
            return 1;
        }

        int setVariant(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto original = subject(lua);
            const auto recipient = player(lua, 3);
            const auto kind = original->mState.mKind;
            if (kind != Kind::NPC && kind != Kind::Creature)
                throw std::invalid_argument("Only NPCs and creatures support variants");

            auto& replication = view.world().mReplication;
            const auto& id = recipient->mState.mCharacter;
            const auto replacement = lua_isnoneornil(lua, 4) ? nullptr : checkObject(lua, 4, view);
            if (replacement)
            {
                if (replacement == original || replacement->mState.mKind != kind
                    || replacement->mState.mNetworkId < 0xff000000u)
                    throw std::invalid_argument("Expected a separate spawned actor of the same class");
                const auto* copy = replication.policy(replacement->mState);
                if (copy && !copy->mOwner.empty() && copy->mOwner != id)
                    throw std::invalid_argument("Variant already belongs to another character");
            }

            auto& variants = replication.edit(original).mVariants;
            if (auto previous = variants.find(id); previous != variants.end())
            {
                if (auto node = view.world().find(previous->second))
                    replication.edit(node).mScope = Scope::ServerOnly;
                else
                    replication.mPolicies[previous->second].mScope = Scope::ServerOnly;
                variants.erase(previous);
            }
            if (replacement)
            {
                auto& copy = replication.edit(replacement);
                copy.mOwner = id;
                copy.mScope = Scope::Owner;
                variants[id] = replacement->mState.mId;
            }
            return 0;
        }

        int canInteract(lua_State* lua)
        {
            auto& view = bindings(lua);
            lua_pushboolean(lua, view.world().mReplication.interacts(
                checkObject(lua, 2, view), checkObject(lua, 3, view)));
            return 1;
        }

        int getEvent(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto name = checkString(lua, 2);
            if (name.empty() || name.size() > 64 || view.world().mEvaluating)
                throw std::invalid_argument("Expected an event name of 1 to 64 bytes outside a rule");
            auto& events = view.mRemoteSignals;
            if (events.size() >= 128 && !events.contains(std::string(name)))
                throw std::runtime_error("Remote event limit reached");
            lua_newtable(lua);
            events[std::string(name)].push(lua);
            const bool server = view.world().authority();
            lua_setfield(lua, -2, server ? "OnServerEvent" : "OnClientEvent");
            const auto bind = [&](const char* field, auto function) {
                lua_pushlightuserdata(lua, &view);
                pushString(lua, name);
                function(field);
            };
            if (server)
            {
                bind("FireClient", [&](const char* field) { setFunction<fireClient>(lua, field, 2); });
                bind("FireAllClients", [&](const char* field) { setFunction<fireAllClients>(lua, field, 2); });
            }
            else
                bind("FireServer", [&](const char* field) { setFunction<fireServer>(lua, field, 2); });
            lua_setreadonly(lua, -1, true);
            return 1;
        }

        int send(lua_State* lua, int first, std::string recipient)
        {
            auto& view = bindings(lua);
            auto& world = view.world();
            auto& pending = world.mReplication.mOutgoing;
            if (world.mEvaluating || pending.size() >= 128 || lua_gettop(lua) - first + 1 > 8)
                throw std::runtime_error("Remote event cannot be queued");
            RemoteMessage message;
            message.mName = checkString(lua, lua_upvalueindex(2));
            message.mPlayer = std::move(recipient);
            for (int index = first; index <= lua_gettop(lua); ++index)
            {
                auto& args = message.mArguments;
                switch (lua_type(lua, index))
                {
                    case LUA_TBOOLEAN:
                        args.emplace_back(checkBoolean(lua, index));
                        break;
                    case LUA_TNUMBER:
                        if (!std::isfinite(checkNumber(lua, index)))
                            throw std::invalid_argument("Expected a finite event number");
                        args.emplace_back(checkNumber(lua, index));
                        break;
                    case LUA_TSTRING:
                        if (checkString(lua, index).size() > 512)
                            throw std::invalid_argument("Event string exceeds 512 bytes");
                        args.emplace_back(std::string(checkString(lua, index)));
                        break;
                    default:
                    {
                        const auto node = checkObject(lua, index, view);
                        if (node->mState.mKind == Kind::Character)
                            throw std::invalid_argument("Use a player or actor instead of a persistent character");
                        args.emplace_back(EventObject{ node->mState.mId });
                    }
                }
            }
            pending.push_back(std::move(message));
            return 0;
        }

        int fireClient(lua_State* lua) { return send(lua, 3, player(lua, 2)->mState.mId); }
        int fireServer(lua_State* lua) { return send(lua, 2, {}); }
        int fireAllClients(lua_State* lua) { return send(lua, 2, {}); }
    }

    void WorldBindings::dispatchRemote(const RemoteMessage& message)
    {
        const auto signal = mRemoteSignals.find(message.mName);
        if (signal == mRemoteSignals.end())
            return;
        const auto sender = mWorld->authority() ? mWorld->find(message.mPlayer) : nullptr;
        if (mWorld->authority() && (!sender || sender->mState.mKind != Kind::Player))
            return;
        for (const auto& argument : message.mArguments)
        {
            if (const auto* ref = std::get_if<EventObject>(&argument))
            {
                const auto node = mWorld->resolve(ref->mId);
                if (!node || node->mState.mKind == Kind::Character
                    || (sender && (!mWorld->mReplication.visible(node->mState, sender)
                        || (mWorld->mInventorySystem
                            && !mWorld->mInventorySystem->canSee(sender->mState.mActor, node->mState)))))
                    return;
            }
        }
        signal->second.emitArguments([&](lua_State* lua) {
            if (sender)
                push(lua, sender);
            for (const auto& argument : message.mArguments)
            {
                if (auto ref = std::get_if<EventObject>(&argument))
                    push(lua, mWorld->resolve(ref->mId));
                else if (auto text = std::get_if<std::string>(&argument))
                    pushString(lua, *text);
                else if (auto flag = std::get_if<bool>(&argument))
                    lua_pushboolean(lua, *flag);
                else
                    lua_pushnumber(lua, std::get<double>(argument));
            }
            return static_cast<int>(message.mArguments.size()) + (sender ? 1 : 0);
        });
    }
}
