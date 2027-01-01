#pragma once

#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace LuaV2
{
    class World;
    struct Node;
    struct ObjectState;
    using ObjectPtr = std::shared_ptr<Node>;

    enum class ReplicationScope : std::uint8_t
    {
        Default, ServerOnly, Owner, Spatial, Global, Custom
    };

    // Character IDs survive disconnects. Connection and actor numbers do not.
    struct ReplicationPolicy
    {
        ReplicationScope mScope = ReplicationScope::Default;
        ReplicationScope mStatScope = ReplicationScope::Default;
        std::string mOwner;
        std::string mInstance;
        std::map<std::string, bool> mVisibility;
        std::map<std::string, std::string> mVariants;
        std::map<std::string, ReplicationScope> mAttributes;
        bool mRequiresRule = false;
        bool operator==(const ReplicationPolicy&) const = default;
    };

    struct EventObject
    {
        std::string mId;
    };

    struct RemoteMessage
    {
        using Argument = std::variant<bool, double, std::string, EventObject>;
        std::string mName;
        std::vector<Argument> mArguments;
        // Routing metadata is never accepted from the wire.
        std::string mPlayer;
    };

    class Replication
    {
    public:
        explicit Replication(World& world) : mWorld(world) {}
        using Rule = std::function<bool(const ObjectPtr&)>;
        using Region = std::set<std::string>;

        void join(const ObjectPtr& player);
        void leave(const ObjectPtr& player);
        ObjectPtr player(const ObjectState& object) const;
        std::string key(const ObjectState& object) const;
        const ReplicationPolicy* policy(const ObjectState& object) const;
        ReplicationPolicy& edit(const ObjectPtr& object);
        void refresh(const ObjectPtr& object);
        void attributeChanged(const ObjectPtr& object);
        void setRule(const ObjectPtr& object, Rule rule);
        void clearRules();
        void inherit(const ObjectPtr& source, const ObjectPtr& copy);
        void forget(const ObjectPtr& object);
        bool visible(const ObjectState& object, const ObjectPtr& viewer, const Region* cells = nullptr) const;
        bool interacts(const ObjectPtr& first, const ObjectPtr& second) const;
        ObjectState project(const ObjectState& object, const ObjectPtr& viewer, const Region* cells = nullptr) const;
        void setAttributeScope(const ObjectPtr& object, const std::string& name, ReplicationScope scope);

        std::map<std::string, ReplicationPolicy, std::less<>> mPolicies;
        std::deque<RemoteMessage> mOutgoing;
        std::function<bool(const ObjectState&, std::string_view)> mInRegion;

        bool permitted(const ObjectState& object, const ObjectPtr& viewer) const;

    private:
        bool custom(const ObjectState& object, const ReplicationPolicy& policy, const ObjectPtr& viewer) const;
        bool spatial(const ObjectState& object, const ObjectPtr& viewer, const Region* cells) const;
        bool owns(const ObjectState& object, const ReplicationPolicy& policy, const ObjectPtr& viewer) const;
        World& mWorld;
        std::map<std::string, ObjectPtr, std::less<>> mPlayers;
        struct CachedRule
        {
            std::string mId;
            Rule mCallback;
            mutable std::map<std::string, bool> mDecisions;
        };
        std::map<std::string, CachedRule, std::less<>> mRules;
    };
}
