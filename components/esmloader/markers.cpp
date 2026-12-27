#include "worldcontent.hpp"
#include "cellindex.hpp"
#include "tes4index.hpp"

#include <components/misc/coordinateconverter.hpp>
#include <components/misc/strings/algorithm.hpp>

#include <cmath>
#include <deque>
#include <limits>
#include <ranges>

namespace EsmLoader
{
    std::optional<ESM::Position> CellContent::markerTransform(std::string_view marker) const
    {
        if (!mTes4 || marker.empty())
            return {};
        for (const auto& item : mTes4->mReferences)
        {
            const auto& ref = item.mReference;
            if (item.mDisposition == Tes4Disposition::Marker
                && (Misc::StringUtils::ciEqual(marker, ref.mEditorId) || Misc::StringUtils::ciEqual(marker, item.mKey)))
                return ref.mPos;
        }
        return {};
    }

    std::optional<LuaV2::Destination> WorldContent::markerPlacement(std::string_view cell, std::string_view marker) const
    {
        if (mIndex && mIndex->mTes4)
        {
            const auto resolved = resolveCell(cell);
            if (!resolved || marker.empty())
                return {};
            const auto find = [&](const CellContent& content) -> std::optional<LuaV2::Destination> {
                if (const auto pose = content.markerTransform(marker))
                    return LuaV2::Destination{ content.mCellName, { pose->pos[0], pose->pos[1], pose->pos[2] }, pose->rot[2] };
                return {};
            };
            if (*resolved == mCellName)
                return find(*this);
            if (const auto it = mAdditionalCells.find(cellKey(*resolved)); it != mAdditionalCells.end())
                return find(it->second);
            return find(readCell(*resolved));
        }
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

    std::optional<Marker> WorldContent::closestMarker(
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
        std::optional<Marker> result;
        for (const auto& [lowerBound, id] : candidates)
        {
            if (lowerBound >= best)
                break;
            for (const auto& [key, ref] : readReferences(*mIndex, id))
            {
                if (ref.mRefID != ESM::RefId::stringRefId(marker))
                    continue;
                const auto& pos = ref.mPos.pos;
                const auto distance = std::hypot(pos[0] - origin.mX, pos[1] - origin.mY, pos[2] - origin.mZ);
                if (distance < best)
                {
                    best = distance;
                    // A marker's location and the cell linked by its door are independent.
                    result = Marker{ { id.serializeText(), { pos[0], pos[1], pos[2] }, ref.mPos.rot[2], true },
                        ref.mTeleport ? resolveCell(ref.mDestCell).value_or("") : "" };
                }
            }
        }
        return result;
    }
}
