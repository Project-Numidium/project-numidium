#include "worldcontent.hpp"
#include "cellindex.hpp"
#include "inventory.hpp"

#include <components/misc/resourcehelpers.hpp>
#include <components/misc/strings/algorithm.hpp>

#include <cmath>

namespace EsmLoader
{
    CellContent WorldContent::readCell(std::string_view name) const
    {
        const auto cellId = cellKey(name);
        CellContent region;
        region.mCellName = name;
        if (const auto grid = mIndex->mPathgrids.find(cellId); grid != mIndex->mPathgrids.end())
            region.mPathgrid = grid->second;
        const auto references = readReferences(*mIndex, cellId);
        if (const auto entry = mIndex->mCells.find(cellId); entry != mIndex->mCells.end())
        {
            region.mRegion = entry->second.mRegion;
            if (entry->second.mData.mFlags & ESM::Cell::QuasiEx)
                region.mEnvironment["Region"] = region.mRegion.serializeText();
            if (entry->second.hasWater())
                region.mWaterLevel = entry->second.mWater;
        }

        if (const auto* exterior = cellId.getIf<ESM::ESM3ExteriorCellRefId>())
        {
            const auto x = exterior->getX();
            const auto y = exterior->getY();
            region.mEnvironment["GridX"] = double(x);
            region.mEnvironment["GridY"] = double(y);
            region.mEnvironment["Region"] = region.mRegion.serializeText();
            region.mWaterLevel = 0.f;
            if (const auto land = mIndex->mLand.find(cellId); land != mIndex->mLand.end())
            {
                region.mLand = std::make_shared<ESM::LandRecordData>();
                land->second.loadData(ESM::Land::DATA_VHGT, *region.mLand);
            }
            if (!region.mLand)
            {
                region.mLand = std::make_shared<ESM::LandRecordData>();
                region.mLand->mHeights.fill(ESM::Land::DEFAULT_HEIGHT);
            }
            region.mEntry = ESM::Position{};
            region.mEntry->pos[0] = (x + 0.5f) * ESM::Land::REAL_SIZE;
            region.mEntry->pos[1] = (y + 0.5f) * ESM::Land::REAL_SIZE;
            region.mEntry->pos[2] = region.mLand->mHeights[ESM::Land::LAND_NUM_VERTS / 2] + 48;
        }
        for (const auto& [id, ref] : references)
        {
            // Travel can still resolve these markers in readReferences, but they have no physical presence.
            if (Misc::ResourceHelpers::isHiddenMarker(ref.mRefID))
                continue;

            placeInventoryObject(mInventory, region.mObjects, ref, region.mCellName);
            const auto& base = ref.mRefID;
            if (const auto model = mIndex->mModels.find(base); model != mIndex->mModels.end())
                region.mPlacements.push_back({ id.toUint32(), model->second, ref.mPos, ref.mScale });
            const auto found = mIndex->mDoors.find(base);
            if (found == mIndex->mDoors.end())
                continue;

            const auto& door = found->second;
            const auto record = "record:" + Misc::StringUtils::lowerCase(base.serializeText());
            region.mDoorRecords.try_emplace(record, LuaV2::ObjectState{ .mId = record,
                .mKind = LuaV2::Kind::Record,
                .mName = door.mName,
                .mModel = door.mModel.getOriginal(),
                .mAttributes = { { "OpenSoundId", door.mOpenSound.serializeText() },
                    { "CloseSoundId", door.mCloseSound.serializeText() } } });
            auto& object = region.mDoors[id.toUint32()];
            object = { .mId = std::to_string(id.toUint32()),
                .mKind = LuaV2::Kind::Door,
                .mName = door.mName,
                .mParent = "cell:" + region.mCellName,
                .mRecord = record,
                .mPosition = { ref.mPos.pos[0], ref.mPos.pos[1], ref.mPos.pos[2] },
                .mRotation = { ref.mPos.rot[0], ref.mPos.rot[1], ref.mPos.rot[2] },
                .mNetworkId = id.toUint32() };
            if (!ref.mOwner.empty())
                object.mAttributes["Owner"] = ref.mOwner.serializeText();
            if (!ref.mFaction.empty())
            {
                object.mAttributes["Faction"] = ref.mFaction.serializeText();
                object.mAttributes["OwnerRank"] = double(ref.mFactionRank);
            }
            if (!ref.mGlobalVariable.empty())
                object.mAttributes["OwnerGlobal"] = ref.mGlobalVariable;
            if (ref.mLockLevel != 0)
                object.mAttributes["LockLevel"] = double(ref.mLockLevel);
            if (ref.mIsLocked)
                object.mAttributes["Locked"] = true;
            if (!ref.mTrap.empty())
                object.mAttributes["Trapped"] = true;
            if (!door.mScript.empty())
                object.mAttributes["Scripted"] = true;
            if (ref.mTeleport)
            {
                object.mAttributes["Teleport"] = true;
                const auto destination = ref.mDestCell.empty()
                    ? ESM::RefId::esm3ExteriorCell(
                          static_cast<int>(std::floor(ref.mDoorDest.pos[0] / ESM::Land::REAL_SIZE)),
                          static_cast<int>(std::floor(ref.mDoorDest.pos[1] / ESM::Land::REAL_SIZE)))
                    : ESM::RefId::stringRefId(ref.mDestCell);
                if (!region.mEntry)
                    region.mEntry = ref.mPos;
                const auto dest = resolveCell(destination.serializeText());
                if (!dest)
                    continue;
                object.mAttributes["DestinationCellId"] = *dest;
                const auto& pos = ref.mDoorDest;
                region.mPortals[id.toUint32()]
                    = { *dest, { pos.pos[0], pos.pos[1], pos.pos[2] }, pos.rot[2], true };
            }
            else if (!region.mDoor.isSet() && door.mScript.empty() && !ref.mIsLocked && ref.mTrap.empty())
            {
                region.mDoor = id;
                region.mDoorPosition = ref.mPos;
            }
        }
        return region;
    }
}
