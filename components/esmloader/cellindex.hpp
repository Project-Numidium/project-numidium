#ifndef NUMIDIUM_COMPONENTS_ESMLOADER_CELLINDEX_HPP
#define NUMIDIUM_COMPONENTS_ESMLOADER_CELLINDEX_HPP

#include <components/esm3/loadcell.hpp>
#include <components/esm3/loaddoor.hpp>
#include <components/esm3/loadland.hpp>
#include <components/navigation/pathnetwork.hpp>
#include <components/vfs/pathutil.hpp>

#include <map>
#include <memory>
#include <set>

namespace EsmLoader
{
    struct Tes4Index;

    // Keep reader offsets in plugin order. Only moved references need a cross-cell lookup.
    struct CellIndex
    {
        std::shared_ptr<const Tes4Index> mTes4;
        std::map<ESM::RefId, ESM::Cell> mCells;
        std::map<ESM::RefId, std::shared_ptr<const Navigation::PathNetwork>> mPathgrids;
        std::map<ESM::FormId, std::pair<ESM::RefId, ESM::CellRef>> mMoves;
        std::map<ESM::RefId, ESM::Land> mLand;
        std::set<ESM::RefId> mBeastRaces;
        std::map<ESM::RefId, ESM::Door> mDoors;
        std::map<ESM::RefId, VFS::Path::Normalized> mModels;
    };

    ESM::RefId cellKey(std::string_view name);
    std::map<ESM::FormId, ESM::CellRef> readReferences(const CellIndex& index, const ESM::RefId& cellId);
}

#endif
