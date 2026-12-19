#include "actorutil.hpp"

#include "../mwbase/environment.hpp"
#include "../mwbase/mechanicsmanager.hpp"
#include "../mwbase/windowmanager.hpp"
#include "../mwbase/world.hpp"
#include "../mwworld/inventorystore.hpp"
#include "drawstate.hpp"

#include "../mwworld/class.hpp"
#include "../mwworld/player.hpp"

#include "../mwmechanics/creaturestats.hpp"
#include "../mwmechanics/magiceffects.hpp"

#include <components/esm3/loadmgef.hpp>

namespace MWMechanics
{
    void changeStance(const MWWorld::Ptr& actor, DrawState newDrawState)
    {
        const auto& cls = actor.getClass();
        auto& stats = cls.getCreatureStats(actor);
        if (stats.getDrawState() == newDrawState)
            return;
        if (newDrawState == MWMechanics::DrawState::Spell)
        {
            bool hasSelectedSpell;
            if (actor == MWBase::Environment::get().getWorld()->getPlayerPtr())
                // For the player selecting spell in UI doesn't change selected spell in CreatureStats (was
                // implemented this way to prevent changing spell during casting, probably should be refactored), so
                // we have to handle the player separately.
                hasSelectedSpell = !MWBase::Environment::get().getWindowManager()->getSelectedSpell().empty();
            else
                hasSelectedSpell = !stats.getSpells().getSelectedSpell().empty();
            if (!hasSelectedSpell)
            {
                const MWWorld::ContainerStore& store = cls.getContainerStore(actor);
                if (store.getSelectedEnchantItem() == store.end())
                    return; // No selected spell and no selected enchanted item; can't use magic stance.
            }
        }
        MWBase::MechanicsManager* mechanics = MWBase::Environment::get().getMechanicsManager();
        // We want to interrupt animation only if attack is preparing, but still is not triggered.
        // Otherwise we will get a "speedshooting" exploit, when player can skip reload animation by hitting "Toggle
        // Weapon" key twice.
        if (mechanics->isAttackPreparing(actor))
            stats.setAttackingOrSpell(false); // interrupt attack
        else if (mechanics->isAttackingOrSpell(actor))
            return; // can't be interrupted; ignore setStance
        stats.setDrawState(newDrawState);
    }

    MWWorld::Ptr getPlayer()
    {
        return MWBase::Environment::get().getWorld()->getPlayerPtr();
    }

    bool isPlayerInCombat()
    {
        return MWBase::Environment::get().getWorld()->getPlayer().isInCombat();
    }

    bool canActorMoveByZAxis(const MWWorld::Ptr& actor)
    {
        MWBase::World* world = MWBase::Environment::get().getWorld();
        return (actor.getClass().canSwim(actor) && world->isSwimming(actor)) || world->isFlying(actor);
    }

    bool hasWaterWalking(const MWWorld::Ptr& actor)
    {
        const MWMechanics::MagicEffects& effects = actor.getClass().getCreatureStats(actor).getMagicEffects();
        return effects.getOrDefault(ESM::MagicEffect::WaterWalking).getMagnitude() > 0;
    }

    bool isTargetMagicallyHidden(const MWWorld::Ptr& actor)
    {
        const MagicEffects& magicEffects = actor.getClass().getCreatureStats(actor).getMagicEffects();
        return (magicEffects.getOrDefault(ESM::MagicEffect::Invisibility).getMagnitude() > 0)
            || (magicEffects.getOrDefault(ESM::MagicEffect::Chameleon).getMagnitude() >= 75);
    }
}
