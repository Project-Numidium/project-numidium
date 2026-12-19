#ifndef NUMIDIUM_MWMECHANICS_ACTORUTIL_H
#define NUMIDIUM_MWMECHANICS_ACTORUTIL_H

namespace MWWorld
{
    class Ptr;
}

namespace MWMechanics
{
    enum class DrawState;
    void changeStance(const MWWorld::Ptr& actor, DrawState newDrawState);
    MWWorld::Ptr getPlayer();
    bool isPlayerInCombat();
    bool canActorMoveByZAxis(const MWWorld::Ptr& actor);
    bool hasWaterWalking(const MWWorld::Ptr& actor);
    bool isTargetMagicallyHidden(const MWWorld::Ptr& actor);
}

#endif
