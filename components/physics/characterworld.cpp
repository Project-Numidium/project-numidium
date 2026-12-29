#include "characterworld.hpp"
#include <components/misc/vector.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace Physics
{
    namespace
    {
        Point point(const Misc::Vec3f& v)
        {
            return { v.x(), v.y(), v.z() };
        }
        Misc::Vec3f vector(Point v)
        {
            return { v.mX, v.mY, v.mZ };
        }

        // Intersect the time intervals where both the discs and the vertical spans overlap.
        void sweepActor(CharacterHit& hit, const Misc::Vec3f& from, const Misc::Vec3f& motion,
            const Misc::Vec3f& center, float radius, float height)
        {
            const auto offset = from - center;
            const float a = motion.x() * motion.x() + motion.y() * motion.y();
            const float b = offset.x() * motion.x() + offset.y() * motion.y();
            const float c = offset.x() * offset.x() + offset.y() * offset.y() - radius * radius;
            float entry = -1;
            float exit = 1;
            if (a > 0)
            {
                const float discriminant = b * b - a * c;
                if (discriminant <= 0)
                    return;
                const float root = std::sqrt(discriminant);
                entry = (-b - root) / a;
                exit = (-b + root) / a;
            }
            else if (c >= 0)
                return;

            bool vertical = false;
            if (motion.z() != 0)
            {
                float first = (-height - offset.z()) / motion.z();
                float last = (height - offset.z()) / motion.z();
                if (first > last)
                    std::swap(first, last);
                vertical = first > entry;
                entry = std::max(first, entry);
                exit = std::min(last, exit);
            }
            else if (std::abs(offset.z()) >= height)
                return;

            if (exit <= std::max(0.f, entry) || entry >= hit.mFraction)
                return;
            const auto end = from + motion * std::max(0.f, entry);
            Misc::Vec3f normal(end.x() - center.x(), end.y() - center.y(), 0);
            if (vertical)
                normal.set(0, 0, offset.z() > 0 ? 1.f : -1.f);
            if (normal.normalize() == 0 || normal * motion >= 0)
                return;
            hit = { end, normal, end, std::max(0.f, entry), true };
        }
    }

    CharacterHit SweepWorld::sweep(const Misc::Vec3f& from, const Misc::Vec3f& to, bool) const
    {
        const auto motion = to - from;
        CharacterHit result{ to };
        Query query{ point(from), point(to), mSettings.mRadius, mSettings.mHeight, false, true };
        query.mMaxSlope = mSettings.mMaxSlope;
        query.mUpwardEscape = mSettings.mUpwardEscape;
        if (const auto hit = mCast(query))
            result = { from + motion * hit->mFraction, vector(hit->mNormal), vector(hit->mPosition), hit->mFraction,
                false, false, hit->mBody };

        for (const auto& [feet, bounds] : mOccupants)
        {
            const auto center = vector(feet) + Misc::Vec3f(0, 0, bounds.mHeight / 2);
            sweepActor(result, from, motion, center, mSettings.mRadius + bounds.mRadius,
                (mSettings.mHeight + bounds.mHeight) / 2);
        }
        return result;
    }

    void SweepWorld::penetrations(const Misc::Vec3f& center, const PenetrationSink& emit) const
    {
        Query query{ point(center), point(center), mSettings.mRadius, mSettings.mHeight, true, true };
        query.mPenetrations = &emit;
        mCast(query);
    }

    GroundContact SweepWorld::groundContact(Point feet) const
    {
        const auto center = vector(feet) + Misc::Vec3f(0, 0, mSettings.mHeight / 2);
        const auto floor = sweep(center, center - Misc::Vec3f(0, 0, 2 * mSettings.mGroundOffset));
        if (floor.mFraction >= 1 || floor.mActor)
            return GroundContact::None;
        if (floor.mPlaneNormal.z() > std::cos(mSettings.mMaxSlope * std::numbers::pi_v<float> / 180)
            || isStepTransition(*this, mSettings, center, floor))
            return GroundContact::Walkable;
        return GroundContact::Steep;
    }

    std::optional<Point> SweepWorld::settle(Point feet, float lift, float depth, float maxDiscrepancy) const
    {
        if (!mCast || !(lift >= 0 && depth > lift && maxDiscrepancy >= 0))
            return {};

        const Point start{ feet.mX, feet.mY, feet.mZ + lift };
        const Point end{ feet.mX, feet.mY, start.mZ - depth };
        const Misc::Vec3f offset(0, 0, mSettings.mHeight / 2);
        const auto floor = sweep(vector(start) + offset, vector(end) + offset);
        if (floor.mFraction >= 1 || floor.mActor)
            return {};

        // The edge of the hull can catch a wall or an overhang well above the floor under the feet.
        float z = floor.mEndPos.z() - offset.z();
        const float minNormal = std::cos(mSettings.mMaxSlope * std::numbers::pi_v<float> / 180);
        if (const auto ray = mCast({ start, end }); ray
            && (std::abs(ray->mPosition.mZ - z) > maxDiscrepancy || floor.mPlaneNormal.z() <= minNormal))
            z = ray->mPosition.mZ;

        feet.mZ = z + mSettings.mGroundOffset;
        return feet;
    }

    Point SweepWorld::findSpawn(Point anchor, bool tryAnchor) const
    {
        for (int distance = tryAnchor ? 0 : 64; distance <= 160; distance += 32)
        {
            for (int direction = 0; direction < (distance == 0 ? 1 : 8); ++direction)
            {
                const float angle = direction * std::numbers::pi_v<float> / 4;
                const float x = std::round(anchor.mX + std::cos(angle) * distance);
                const float y = std::round(anchor.mY + std::sin(angle) * distance);
                const auto floor = mCast({ { x, y, anchor.mZ + 64 }, { x, y, anchor.mZ - 256 } });
                if (!floor)
                    continue;
                Point feet{ x, y, std::ceil(floor->mPosition.mZ + mSettings.mGroundOffset) };
                const auto overlaps = [&] {
                    const Point center{ x, y, feet.mZ + mSettings.mHeight / 2 };
                    return mCast({ center, center, mSettings.mRadius, mSettings.mHeight, true, true }).has_value();
                };
                if (overlaps())
                {
                    // On a slope the uphill edge of the cylinder reaches ground before the center ray.
                    // Retry at the same XY, limited to one step so we cannot climb onto an overhang.
                    const float lift = mSettings.mStepUp;
                    const auto adjusted = settle(feet, lift, lift + 2 * mSettings.mGroundOffset, lift);
                    if (!adjusted || adjusted->mZ <= feet.mZ || adjusted->mZ > feet.mZ + lift)
                        continue;
                    feet.mZ = std::ceil(adjusted->mZ);
                    if (overlaps())
                        continue;
                }
                const bool occupied = std::ranges::any_of(mOccupants, [&](const Occupant& other) {
                    const auto& [base, bounds] = other;
                    return base.mZ < feet.mZ + mSettings.mHeight && feet.mZ < base.mZ + bounds.mHeight
                        && std::hypot(base.mX - x, base.mY - y) < mSettings.mRadius + bounds.mRadius + mSettings.mGroundOffset;
                });
                if (!occupied && supported(feet))
                    return feet;
            }
        }
        throw std::runtime_error("No clear spawn near the entry point");
    }
}
