#include "privateworld.hpp"

#include "../mwbase/environment.hpp"
#include "../mwbase/windowmanager.hpp"
#include "../mwbase/world.hpp"
#include "../mwmechanics/creaturestats.hpp"
#include "../mwworld/action.hpp"
#include "../mwworld/cellstore.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/datetimemanager.hpp"
#include "../mwworld/scene.hpp"
#include "../mwworld/worldmodel.hpp"

#include <algorithm>
#include <utility>

namespace LuaV2
{
    namespace
    {
        using MWWorld::Ptr;

        // An empty type keeps this target on its existing activation path.
        std::string_view activationType(const Ptr& target)
        {
            if (target.isEmpty())
                return {};

            if (target.getType() == ESM::REC_NPC_ || target.getType() == ESM::REC_CREA)
            {
                // Keep the native corpse, pickpocket and scripted activation routes.
                if (!target.getClass().getScript(target).empty()
                    || target.getClass().getCreatureStats(target).isDead())
                    return {};
                return target.getType() == ESM::REC_NPC_ ? "NPC" : "Creature";
            }
            if (target.getType() == ESM::REC_DOOR)
            {
                const auto& ref = target.getCellRef();
                if (!ref.getTeleport() && !ref.isLocked() && ref.getTrap().empty()
                    && target.getClass().getScript(target).empty())
                    return "Door";
            }
            return {};
        }

        std::string_view sourceName(ActivationSource source)
        {
            switch (source)
            {
                case ActivationSource::Player:
                    return "Player";
                case ActivationSource::MWScript:
                    return "MWScript";
                case ActivationSource::Simulation:
                    return "Simulation";
            }
            throw std::logic_error("Unknown activation source");
        }

        bool available(const Ptr& ptr)
        {
            return ptr.isInCell() && !ptr.getBase()->isDeleted() && ptr.getRefData().isEnabled()
                && MWBase::Environment::get().getWorldScene()->isCellActive(*ptr.getCell());
        }

        bool canActivate(const Ptr& target, const Ptr& actor, ActivationSource source)
        {
            auto& world = *MWBase::Environment::get().getWorld();
            if (world.getTimeManager()->isPaused() || !available(target) || !available(actor)
                || !actor.getClass().isActor())
                return false;
            const auto& stats = actor.getClass().getCreatureStats(actor);
            if (stats.isDead() || stats.isParalyzed() || stats.getKnockedDown())
                return false;

            // The focus ray checks the actual hit point and includes telekinesis reach.
            if (source == ActivationSource::Player)
                return actor == world.getPlayerPtr() && !MWBase::Environment::get().getWindowManager()->isGuiMode()
                    && world.getFocusObject() == target;

            if (target.getCell() != actor.getCell()
                && (!actor.getCell()->isExterior() || !target.getCell()->isExterior()))
                return false;
            const auto offset = target.getRefData().getPosition().asVec3() - actor.getRefData().getPosition().asVec3();
            return offset.length() <= world.getMaxActivationDistance();
        }

        ActivationDecision activate(
            Network::PrivateSession& session, const Ptr& target, const Ptr& actor, ActivationSource source)
        {
            const auto type = activationType(target);
            if (!session.admitted() || type.empty() || actor.isEmpty() || !canActivate(target, actor, source))
                return ActivationDecision::Reject;

            auto& world = *MWBase::Environment::get().getWorld();
            std::string action;
            const auto decision = session.activation().decide({
                .mActor = actor.getCellRef().getRefNum().toString(),
                .mCharacter = actor == world.getPlayerPtr() ? session.identity().mCharacter.toString() : std::string{},
                .mTarget = target.getCellRef().getRefNum().toString(),
                .mTargetType = std::string(type),
                .mSource = std::string(sourceName(source)),
            }, &action);
            const auto node = session.world().find(target.getCellRef().getRefNum().toString());
            if (decision == ActivationDecision::Reject || !node)
                return ActivationDecision::Reject;

            const auto actorId = actor.getCellRef().getRefNum().toString();
            if (decision == ActivationDecision::Handled
                || (source != ActivationSource::MWScript && !target.getRefData().activate()))
            {
                session.world().activated(node->mState, actorId, "Handled", node->mState.mPosition);
                return ActivationDecision::Handled;
            }

            if (node->mState.mKind == Kind::Door)
            {
                if (action != "Open" && action != "Close")
                    return ActivationDecision::Reject;
                session.world().setOpen(node, action == "Open");
                world.breakInvisibility(actor);
            }
            else if (action == "Interact")
            {
                world.breakInvisibility(actor);
                target.getClass().activate(target, actor)->execute(actor);
            }
            else
                return ActivationDecision::Reject;
            session.world().activated(node->mState, actorId, action, node->mState.mPosition);
            return decision;
        }
    }

    bool PrivateWorld::requestActivation(const Ptr& target, const Ptr& actor, ActivationSource source)
    {
        if (activationType(target).empty())
            return false;
        if (!mSession || actor.isEmpty())
            return true;

        // MWScript must see the result before the next instruction. Other producers may run on a worker.
        if (source == ActivationSource::MWScript)
            activate(*mSession, target, actor, source);
        else
        {
            const PendingActivation request{ target.getCellRef().getRefNum(), actor.getCellRef().getRefNum(), source };
            if (std::ranges::find(mActivations, request) == mActivations.end())
                mActivations.push_back(request);
        }
        return true;
    }

    void PrivateWorld::processActivations()
    {
        if (!mSession)
            return;
        if (const auto requested = mSession->takeActivationRequest())
        {
            auto& world = *MWBase::Environment::get().getWorld();
            const auto target = world.getFocusObject();
            if (target.isEmpty() || target.getCellRef().getRefNum().toString() != *requested
                || !requestActivation(target, world.getPlayerPtr(), ActivationSource::Player))
                mSession->reportActivation(*requested, ActivationDecision::Reject);
        }
        if (mActivations.empty())
            return;
        auto& model = *MWBase::Environment::get().getWorldModel();
        for (const auto& request : std::exchange(mActivations, {}))
        {
            const auto target = model.getPtr(request.mTarget);
            const auto actor = model.getPtr(request.mActor);
            const auto result = activate(*mSession, target, actor, request.mSource);
            if (request.mSource == ActivationSource::Player)
                mSession->reportActivation(request.mTarget.toString(), result);
        }
    }
}
