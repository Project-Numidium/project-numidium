#include "cellindex.hpp"
#include "tes4index.hpp"
#include "worldcontent.hpp"

#include <components/esm3/esmreader.hpp>
#include <components/misc/strings/algorithm.hpp>
#include <components/toutf8/toutf8.hpp>

namespace EsmLoader
{
    ESM::RefId cellKey(std::string_view name)
    {
        return name.starts_with("Esm3ExteriorCell:") ? ESM::RefId::deserializeText(name)
                                                     : ESM::RefId::stringRefId(name);
    }

    std::vector<std::uint32_t> WorldContent::placementsForRecord(std::string_view record) const
    {
        if (mIndex)
            if (const auto it = mIndex->mByRecord.find(ESM::RefId::stringRefId(record)); it != mIndex->mByRecord.end())
                return it->second;
        return {};
    }

    std::optional<LuaV2::ReferenceSnapshot> WorldContent::readPlacement(std::uint32_t id) const
    {
        if (!mIndex)
            return {};
        if (mIndex->mTes4)
            return mIndex->mTes4->readPlacement(ESM::FormId::fromUint32(id));
        const auto it = mIndex->mPlacements.find(id);
        if (it == mIndex->mPlacements.end())
            return {};
        const auto& [parent, base, pose] = it->second;
        const auto name = resolveCell(parent.serializeText());
        if (!name)
            return {};
        const auto cell = "cell:" + *name;
        return LuaV2::ReferenceSnapshot{ std::to_string(id), Misc::StringUtils::lowerCase(base.serializeText()),
            cell, parent.getIf<ESM::ESM3ExteriorCellRefId>() ? "exterior" : cell,
            { pose.pos[0], pose.pos[1], pose.pos[2] }, { pose.rot[0], pose.rot[1], pose.rot[2] } };
    }

    std::optional<std::string> WorldContent::resolveCell(std::string_view name) const
    {
        if (name.empty())
            return {};
        if (Misc::StringUtils::ciEqual(name, mCellName))
            return mCellName;
        if (mIndex && mIndex->mTes4)
        {
            if (const auto* cell = mIndex->mTes4->findCell(name))
                return cell->mEditorId;
            return {};
        }

        ESM::RefId id;
        try
        {
            id = cellKey(name);
        }
        catch (const std::runtime_error&)
        {
            return {};
        }
        if (const auto it = mAdditionalCells.find(id); it != mAdditionalCells.end())
            return it->second.mCellName;
        if (!mIndex)
            return {};
        if (const auto it = mIndex->mCells.find(id); it != mIndex->mCells.end())
            return id.getIf<ESM::ESM3ExteriorCellRefId>() ? it->first.serializeText() : it->second.mName;
        // TES3 has a continuous exterior, including ocean without explicit CELL records.
        if (id.getIf<ESM::ESM3ExteriorCellRefId>())
            return id.serializeText();
        return {};
    }

    std::map<ESM::FormId, ESM::CellRef> readReferences(const CellIndex& index, const ESM::RefId& cellId)
    {
        std::map<ESM::FormId, ESM::CellRef> references;
        if (const auto entry = index.mCells.find(cellId); entry != index.mCells.end())
        {
            const auto& cell = entry->second;
            ToUTF8::Utf8Encoder encoder(ToUTF8::WINDOWS_1252);
            ESM::ESMReader reader;
            reader.setEncoder(&encoder);
            for (std::size_t i = 0; i < cell.mContextList.size(); ++i)
            {
                cell.restore(reader, i);
                ESM::CellRef ref;
                bool deleted;
                while (ESM::Cell::getNextRef(reader, ref, deleted))
                {
                    const auto id = ref.mRefNum;
                    if (deleted || index.mMoves.contains(id))
                        references.erase(id);
                    else if (id.mIndex != 0 && id.mIndex <= 0x00ffffff)
                        references.insert_or_assign(id, ref);
                }
            }
        }
        else if (!cellId.getIf<ESM::ESM3ExteriorCellRefId>())
            throw std::runtime_error("Could not find interior " + cellId.serializeText());

        for (const auto& [id, move] : index.mMoves)
            if (move.first == cellId)
                references.insert_or_assign(id, move.second);

        return references;
    }
}
