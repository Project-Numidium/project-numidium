#ifndef NUMIDIUM_COMPONENTS_PHYSICS_CHARACTERWORLD_HPP
#define NUMIDIUM_COMPONENTS_PHYSICS_CHARACTERWORLD_HPP

#include "character.hpp"
#include "query.hpp"
#include <components/misc/vector.hpp>

#include <span>

namespace Physics
{
    enum class GroundContact
    {
        None,
        Steep,
        Walkable,
    };

    // A server scene and a graphical client's synchronized scene use the same swept hull.
    class SweepWorld final : public CharacterWorld
    {
    public:
        SweepWorld(const Cast& cast, const CharacterSettings& settings, std::span<const Occupant> occupants)
            : mCast(cast)
            , mSettings(settings)
            , mOccupants(occupants)
        {
        }

        CharacterHit sweep(const Misc::Vec3f& from, const Misc::Vec3f& to, bool shortTrace = false) const override;
        void penetrations(const Misc::Vec3f& center, const PenetrationSink& emit) const override;
        Point findSpawn(Point anchor, bool tryAnchor = false) const;
        // Find support under the original XY without searching for a different spawn point.
        std::optional<Point> settle(Point feet, float lift, float depth, float maxDiscrepancy) const;
        GroundContact groundContact(Point feet) const;
        bool supported(Point feet) const { return groundContact(feet) == GroundContact::Walkable; }

    private:
        const Cast& mCast;
        const CharacterSettings& mSettings;
        std::span<const Occupant> mOccupants;
    };
}
#endif
