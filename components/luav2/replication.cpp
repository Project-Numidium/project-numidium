#include "replication.hpp"

#include "actorstats.hpp"
#include "world.hpp"

#include <components/debug/debuglog.hpp>

#include <stdexcept>

namespace LuaV2
{
    using Scope = ReplicationScope;

    void Replication::join(const ObjectPtr& player)
    {
        if (!player->mState.mActor.empty())
            mPlayers[player->mState.mActor] = player;
    }

    void Replication::leave(const ObjectPtr& player)
    {
        for (auto& [id, rule] : mRules)
            rule.mDecisions.erase(player->mState.mCharacter);
        mPlayers.erase(player->mState.mActor);
    }

    ObjectPtr Replication::player(const ObjectState& object) const
    {
        if (object.mKind == Kind::Player)
            return mWorld.find(object.mId);
        if (object.mKind == Kind::Character)
            return mWorld.find(object.mParent);
        const auto it = mPlayers.find(object.mId);
        return it == mPlayers.end() ? nullptr : it->second;
    }

    std::string Replication::key(const ObjectState& object) const
    {
        if (object.mKind == Kind::Actor || object.mKind == Kind::Player)
            if (const auto owner = player(object))
                return (object.mKind == Kind::Player ? "@player:" : "@actor:") + owner->mState.mCharacter;
        return object.mId;
    }

    const ReplicationPolicy* Replication::policy(const ObjectState& object) const
    {
        if (mPolicies.empty())
            return nullptr;
        const auto it = mPolicies.find(key(object));
        return it == mPolicies.end() ? nullptr : &it->second;
    }

    ReplicationPolicy& Replication::edit(const ObjectPtr& object)
    {
        if (!mWorld.authority() || mWorld.mEvaluating || !object || !object->mValid)
            throw std::runtime_error("Only SERVER may configure replication on a live object");
        mWorld.mSimulationDirty = true;
        refresh(object);
        return mPolicies[key(object->mState)];
    }

    namespace
    {
        constexpr const char* targetKeys[] = { "LookTarget", "CombatTarget", "ConversationTarget" };

        void refreshRelated(World& world, const ObjectState& object)
        {
            const auto& id = object.mId;
            world.refresh(id);
            world.refresh("equipment:" + id);
            const auto bag = object.mKind == Kind::Inventory ? id : "inventory:" + id;
            world.refresh(bag);
            if (!world.find(bag) && !isA(object.mKind, "Actor"))
                return;

            // Open inventories and presentation targets must lose stale references on revocation.
            for (const auto& [child, node] : world.objects())
            {
                const auto& state = node->mState;
                if (state.mParent == bag)
                    world.refresh(child);
                if ((state.mInteraction && (state.mInteraction->mTarget == id || state.mInteraction->mSpeaker == id))
                    || (state.mSpeech && state.mSpeech->mSpeaker == id))
                    world.refresh(child);
                if (!isA(state.mKind, "Actor"))
                    continue;
                for (const auto* name : targetKeys)
                {
                    const auto target = state.mAttributes.find(name);
                    if (target != state.mAttributes.end() && target->second == Value(id))
                        world.refresh(child);
                }
            }
        }
    }

    void Replication::refresh(const ObjectPtr& object)
    {
        if (const auto it = mRules.find(key(object->mState)); it != mRules.end())
            it->second.mDecisions.clear();
        refreshRelated(mWorld, object->mState);
    }

    void Replication::attributeChanged(const ObjectPtr& object)
    {
        if (mRules.empty())
            return;
        const auto viewer = player(object->mState);
        if (viewer)
        {
            for (auto& [id, rule] : mRules)
                if (rule.mDecisions.erase(viewer->mState.mCharacter))
                    if (auto subject = mWorld.find(rule.mId))
                        refreshRelated(mWorld, subject->mState);
        }
        if (mRules.contains(key(object->mState)))
            refresh(object);
    }

    void Replication::setRule(const ObjectPtr& object, Rule rule)
    {
        auto& config = edit(object);
        config.mRequiresRule = !!rule;
        const auto id = key(object->mState);
        if (rule)
            mRules[id] = { object->mState.mId, std::move(rule), {} };
        else
            mRules.erase(id);
    }

    void Replication::inherit(const ObjectPtr& source, const ObjectPtr& copy)
    {
        if (const auto* config = policy(source->mState))
        {
            edit(copy) = *config;
            if (const auto it = mRules.find(key(source->mState)); it != mRules.end())
                setRule(copy, it->second.mCallback);
        }
    }

    void Replication::forget(const ObjectPtr& object)
    {
        const auto id = key(object->mState);
        if (mPolicies.erase(id))
            mWorld.mSimulationDirty = true;
        mRules.erase(id);
        if (!isA(object->mState.mKind, "Actor"))
            return;
        for (auto& [original, config] : mPolicies)
            if (std::erase_if(config.mVariants, [&](const auto& pair) { return pair.second == id; }))
                if (auto node = mWorld.find(original))
                    refresh(node);
    }

    void Replication::clearRules()
    {
        mRules.clear();
    }

    bool Replication::custom(const ObjectState& object, const ReplicationPolicy& config, const ObjectPtr& viewer) const
    {
        const auto& character = viewer->mState.mCharacter;
        if (config.mRequiresRule)
        {
            const auto it = mRules.find(key(object));
            // A restored rule stays closed until SERVER scripts reattach its callback.
            if (it == mRules.end())
                return false;
            auto& rule = it->second;
            auto [decision, fresh] = rule.mDecisions.try_emplace(character, false);
            if (fresh)
            {
                try
                {
                    WorldEvaluation guard(mWorld);
                    decision->second = rule.mCallback(viewer);
                }
                catch (const std::exception& error)
                {
                    Log(Debug::Error) << "Replication rule for " << object.mId << ": " << error.what();
                }
            }
            if (!decision->second)
                return false;
        }
        const auto it = config.mVisibility.find(character);
        if (it != config.mVisibility.end())
            return it->second;
        return config.mRequiresRule && config.mScope != Scope::Custom;
    }

    bool Replication::owns(const ObjectState& object, const ReplicationPolicy& config, const ObjectPtr& viewer) const
    {
        if (!config.mOwner.empty())
            return config.mOwner == viewer->mState.mCharacter;
        if (player(object) == viewer)
            return true;
        if (auto parent = mWorld.find(object.mParent))
        {
            if (player(parent->mState) == viewer || parent->mState.mParent == viewer->mState.mActor)
                return true;
            if (const auto* holder = policy(parent->mState))
                return holder->mOwner == viewer->mState.mCharacter;
        }
        return false;
    }

    bool Replication::spatial(const ObjectState& object, const ObjectPtr& viewer, const Region* cells) const
    {
        const auto& cell = object.mKind == Kind::Cell ? object.mId : object.mParent;
        if (!cell.starts_with("cell:"))
            return true;
        if (cells)
            return cells->contains(cell);
        if (const auto actor = mWorld.find(viewer->mState.mActor); actor && mInRegion)
            return mInRegion(actor->mState, cell);
        return true;
    }

    bool Replication::permitted(const ObjectState& object, const ObjectPtr& viewer) const
    {
        if (!viewer || !viewer->mValid)
            return false;
        if (object.mId == viewer->mState.mActor || object.mId == viewer->mState.mId
            || object.mId == viewer->mState.mCharacter)
            return true;

        if (object.mKind == Kind::Equipment || object.mKind == Kind::Inventory
            || (object.mStack && object.mParent.starts_with("inventory:")))
        {
            const auto parent = mWorld.find(object.mParent);
            if (!parent || !permitted(parent->mState, viewer))
                return false;
        }

        const auto* config = policy(object);
        if (config)
        {
            if (config->mScope == Scope::ServerOnly || config->mVariants.contains(viewer->mState.mCharacter))
                return false;
            if (config->mScope == Scope::Owner && !owns(object, *config, viewer))
                return false;
            const auto access = config->mVisibility.find(viewer->mState.mCharacter);
            if (access != config->mVisibility.end() && !access->second)
                return false;
            if ((config->mScope == Scope::Custom || config->mRequiresRule) && !custom(object, *config, viewer))
                return false;
        }
        if (object.mKind == Kind::Actor || (config && !config->mInstance.empty()))
        {
            const auto actor = mWorld.find(viewer->mState.mActor);
            const auto* audience = actor ? policy(actor->mState) : nullptr;
            const std::string_view instance = audience ? std::string_view(audience->mInstance) : std::string_view{};
            if (config ? config->mInstance != instance : !instance.empty())
                return false;
        }
        return true;
    }

    bool Replication::visible(const ObjectState& object, const ObjectPtr& viewer, const Region* cells) const
    {
        if (!permitted(object, viewer))
            return false;
        if (object.mKind == Kind::Equipment || object.mKind == Kind::Inventory
            || (object.mStack && object.mParent.starts_with("inventory:")))
        {
            const auto parent = mWorld.find(object.mParent);
            return parent && visible(parent->mState, viewer, cells);
        }
        const auto* config = policy(object);
        // Cells and records are metadata. Placed objects are spatial unless explicitly made global.
        if (config && config->mScope == Scope::Global)
            return true;
        if (object.mKind == Kind::Cell || object.mKind == Kind::Record)
            return true;
        return spatial(object, viewer, cells);
    }

    bool Replication::interacts(const ObjectPtr& first, const ObjectPtr& second) const
    {
        if (!first || !second || !first->mValid || !second->mValid)
            return false;
        if (!mWorld.authority() || first == second)
            return true;
        const auto& a = first->mState;
        const auto& b = second->mState;
        if (mPolicies.empty())
            return true;
        // Range and reach belong to each action. A follower can cross after its leader has left.
        const auto left = player(a);
        const auto right = player(b);
        if (left || right)
            return (!left || permitted(b, left)) && (!right || permitted(a, right));

        const auto* one = policy(a);
        const auto* two = policy(b);
        if ((one && one->mScope == Scope::ServerOnly) || (two && two->mScope == Scope::ServerOnly))
            return false;
        // A private actor must not occupy, target, or obstruct the shared copy.
        const std::string_view x = one ? std::string_view(one->mInstance) : std::string_view{};
        const std::string_view y = two ? std::string_view(two->mInstance) : std::string_view{};
        if (x != y)
            return false;
        const auto restricted = [](const auto* p) {
            return p && (p->mScope == Scope::Owner || p->mScope == Scope::Custom
                || p->mRequiresRule || !p->mVisibility.empty() || !p->mVariants.empty());
        };
        if (!restricted(one) && !restricted(two))
            return true;
        for (const auto& [id, viewer] : mPlayers)
            if (permitted(a, viewer) && permitted(b, viewer))
                return true;
        return false;
    }

    ObjectState Replication::project(const ObjectState& object, const ObjectPtr& viewer, const Region* cells) const
    {
        auto result = object;
        const auto hidden = [&](const std::string& id) {
            const auto target = mWorld.find(id);
            return target && !visible(target->mState, viewer, cells);
        };
        if (result.mInteraction && (object.mCharacter != viewer->mState.mCharacter
                || hidden(result.mInteraction->mTarget) || hidden(result.mInteraction->mSpeaker)))
            result.mInteraction.reset();
        if (result.mSpeech)
        {
            if (object.mCharacter != viewer->mState.mCharacter)
                result.mSpeech.reset();
            else if (hidden(result.mSpeech->mSpeaker))
                result.mSpeech->mSpeaker.clear();
        }
        if (result.mMorrowind)
        {
            const auto node = mWorld.find(object.mId);
            const auto* config = policy(object);
            auto scope = config ? config->mStatScope : Scope::Default;
            if (scope == Scope::Default)
                scope = object.mKind == Kind::Actor ? Scope::Owner : Scope::ServerOnly;

            // A wider stat scope never makes the actor itself visible.
            const bool allowed = scope == Scope::Global
                || (scope == Scope::Spatial && spatial(object, viewer, cells))
                || (scope == Scope::Owner && (config ? owns(object, *config, viewer) : player(object) == viewer))
                || (scope == Scope::Custom && config && custom(object, *config, viewer));
            const auto stats = node ? actorStats(mWorld, node) : nullptr;
            result.mMorrowind->mStats = allowed ? stats : nullptr;
            if (!allowed)
            {
                result.mAttributes.erase("LevelProgress");
                result.mAttributes.erase("CanLevelUp");
                result.mAttributes.erase("Fatigue");
                if (stats)
                    std::erase_if(result.mAttributes, [&](const auto& entry) { return stats->contains(entry.first); });
            }
            else if (node && node->mPrivate.contains("Fatigue"))
                result.mAttributes["Fatigue"] = node->mPrivate.at("Fatigue");
        }
        if (isA(object.mKind, "Actor"))
        {
            for (const auto* name : targetKeys)
            {
                const auto it = result.mAttributes.find(name);
                if (it != result.mAttributes.end())
                    if (const auto* id = std::get_if<std::string>(&it->second); id && hidden(*id))
                        result.mAttributes.erase(it);
            }
        }
        if (const auto* config = policy(object))
        {
            for (const auto& [name, scope] : config->mAttributes)
            {
                if ((scope == Scope::Owner && !owns(object, *config, viewer))
                    || (scope == Scope::Custom && !custom(object, *config, viewer))
                    || (scope == Scope::Spatial && !spatial(object, viewer, cells))
                    || scope == Scope::ServerOnly)
                    result.mAttributes.erase(name);
            }
        }
        result.mViewerData.clear();
        if (mWorld.mProjectViewerData)
            mWorld.mProjectViewerData(result, viewer);
        return result;
    }

    void Replication::setAttributeScope(const ObjectPtr& object, const std::string& name, Scope scope)
    {
        const auto* config = policy(object->mState);
        if (scope == Scope::Default || scope == Scope::ServerOnly || scope == Scope::Global)
        {
            if (config && config->mAttributes.contains(name))
                edit(object).mAttributes.erase(name);
        }
        else if (!config || !config->mAttributes.contains(name) || config->mAttributes.at(name) != scope)
            edit(object).mAttributes[name] = scope;
    }
}
