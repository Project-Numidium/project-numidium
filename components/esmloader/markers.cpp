#include "worldcontent.hpp"
#include "cellindex.hpp"

#include <components/misc/coordinateconverter.hpp>

#include <cmath>
#include <deque>
#include <limits>
#include <ranges>

namespace EsmLoader
{
    std::optional<LuaV2::Destination> WorldContent::markerPlacement(std::string_view cell, std::string_view marker) const
    {
        const auto id = cellKey(cell);
        if (!mIndex || !mIndex->mCells.contains(id))
            return {};

        const auto record = ESM::RefId::stringRefId(marker);
        for (const auto& [key, ref] : readReferences(*mIndex, id))
        {
            if (ref.mRefID == record)
            {
                const auto& pos = ref.mPos.pos;
                return LuaV2::Destination{ std::string(cell), { pos[0], pos[1], pos[2] }, ref.mPos.rot[2] };
            }
        }
        return {};
    }

    std::optional<LuaV2::Destination> WorldContent::closestMarker(
        std::string_view cell, LuaV2::Point origin, std::string_view marker) const
    {
        if (!mIndex)
            return {};
        // An interior's coordinates are local. Follow its exits to the nearest outdoor doorway.
        std::deque<ESM::RefId> pending{ cellKey(cell) };
        std::set<ESM::RefId> visited;
        bool exterior = pending.front().getIf<ESM::ESM3ExteriorCellRefId>() != nullptr;
        while (!exterior && !pending.empty())
        {
            const auto id = pending.front();
            pending.pop_front();
            if (!visited.insert(id).second || !mIndex->mCells.contains(id))
                continue;
            for (const auto& [key, ref] : readReferences(*mIndex, id))
            {
                if (!ref.mTeleport)
                    continue;
                if (!ref.mDestCell.empty())
                {
                    pending.push_back(cellKey(ref.mDestCell));
                    continue;
                }
                const auto& pos = ref.mDoorDest.pos;
                origin = { pos[0], pos[1], pos[2] };
                exterior = true;
                break;
            }
        }
        if (!exterior)
            return {};

        // Read only placements in candidate cells, without activating them or loading meshes.
        std::multimap<float, ESM::RefId> candidates;
        constexpr float size = ESM::Land::REAL_SIZE;
        for (const auto& [id, entry] : mIndex->mCells)
        {
            if (const auto* grid = id.getIf<ESM::ESM3ExteriorCellRefId>())
            {
                const float x = grid->getX() * size;
                const float y = grid->getY() * size;
                candidates.emplace(std::hypot(origin.mX - std::clamp(origin.mX, x, x + size),
                    origin.mY - std::clamp(origin.mY, y, y + size)), id);
            }
        }
        float best = std::numeric_limits<float>::max();
        std::optional<LuaV2::Destination> result;
        for (const auto& [lowerBound, id] : candidates)
        {
            if (lowerBound >= best)
                break;
            for (const auto& [key, ref] : readReferences(*mIndex, id))
            {
                if (!ref.mTeleport || ref.mDestCell.empty() || ref.mRefID != ESM::RefId::stringRefId(marker))
                    continue;
                const auto& pos = ref.mPos.pos;
                const auto distance = std::hypot(pos[0] - origin.mX, pos[1] - origin.mY, pos[2] - origin.mZ);
                const auto destination = resolveCell(ref.mDestCell);
                if (destination && distance < best)
                {
                    best = distance;
                    const auto& door = ref.mDoorDest;
                    result = LuaV2::Destination{ *destination, { door.pos[0], door.pos[1], door.pos[2] }, door.rot[2], true };
                }
            }
        }
        return result;
    }
}
