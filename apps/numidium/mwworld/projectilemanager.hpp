#ifndef NUMIDIUM_MWWORLD_PROJECTILEMANAGER_H
#define NUMIDIUM_MWWORLD_PROJECTILEMANAGER_H

#include <components/misc/rotation.hpp>
#include <components/misc/vector.hpp>
#include <optional>
#include <string>

#include <memory>

#include <components/esm3/effectlist.hpp>
#include <components/vfs/pathutil.hpp>

#include "../mwbase/soundmanager.hpp"

#include "../mwmechanics/movingtarget.hpp"

#include "ptr.hpp"

namespace MWPhysics
{
    class PhysicsSystem;
}

namespace Loading
{
    class Listener;
}


namespace Resource
{
    class ResourceSystem;
}

namespace MWRender
{
    class EffectModel;
    class RenderingManager;
}

namespace MWWorld
{

    class ProjectileManager
    {
    public:
        ProjectileManager(MWRender::RenderingManager* rendering, MWPhysics::PhysicsSystem* physics);

        /// If caster is an actor, the bolt is aimed at movingTarget if given, otherwise the actor's facing orientation
        /// is used. If caster is not an actor, fallbackDirection is used.
        void launchMagicBolt(const ESM::RefId& spellId, const MWWorld::Ptr& caster,
            const Misc::Vec3f& fallbackDirection, ESM::RefNum item,
            const std::optional<MWMechanics::MovingTarget>& movingTarget);

        void launchProjectile(const MWWorld::Ptr& actor, const MWWorld::ConstPtr& projectile, const Misc::Vec3f& pos,
            const Misc::Rotation& orient, const MWWorld::Ptr& bow, float speed, float attackStrength,
            float attackWindUp);

        void updateCasters();

        void update(float dt);

        void processHits();

        /// Removes all current projectiles. Should be called when switching to a new worldspace.
        void clear();

        void write(ESM::ESMWriter& writer, Loading::Listener& progress) const;
        bool readRecord(ESM::ESMReader& reader, uint32_t type);
        size_t countSavedGameRecords() const;
        void saveLoaded(const ESM::ESMReader& reader);

    private:
        MWRender::RenderingManager* mRendering;
        MWPhysics::PhysicsSystem* mPhysics;
        float mCleanupTimer;

        struct State
        {
            Misc::Vec3f mPosition;
            Misc::Rotation mOrientation;
            std::shared_ptr<MWRender::EffectModel> mVisual;

            ESM::RefNum mCaster;
            MWWorld::Ptr mCasterHandle;

            MWWorld::Ptr getCaster();

            // MW-ids of a magic projectile
            std::vector<ESM::RefId> mIdMagic;

            // MW-id of an arrow projectile
            ESM::RefId mIdArrow;

            int mProjectileId;
            bool mToDelete;
        };

        struct MagicBoltState : public State
        {
            ESM::RefId mSpellId;

            // Name of item to display as effect source in magic menu (in case we casted an enchantment)
            std::string mSourceName;

            ESM::EffectList mEffects;

            float mSpeed;
            // Refnum of the casting item
            ESM::RefNum mItem;

            std::vector<MWBase::Sound*> mSounds;
            std::set<ESM::RefId> mSoundIds;
        };

        struct ProjectileState : public State
        {
            // RefID of the bow or crossbow the actor was using when this projectile was fired (may be empty)
            ESM::RefId mBowId;

            Misc::Vec3f mVelocity;
            float mAttackStrength;
            float mAttackWindUp;
        };

        std::vector<MagicBoltState> mMagicBolts;
        std::vector<ProjectileState> mProjectiles;

        void cleanupProjectile(ProjectileState& state);
        void cleanupMagicBolt(MagicBoltState& state);
        void periodicCleanup(float dt);

        void moveProjectiles(float dt);
        void moveMagicBolts(float dt);

        void createModel(State& state, VFS::Path::NormalizedView model, const Misc::Vec3f& pos,
            const Misc::Rotation& orient, bool rotate, bool createLight, Misc::Vec4f lightDiffuseColor,
            VFS::Path::NormalizedView texture = {});
        void update(State& state, float duration);

        void operator=(const ProjectileManager&);
        ProjectileManager(const ProjectileManager&);
    };

}

#endif
