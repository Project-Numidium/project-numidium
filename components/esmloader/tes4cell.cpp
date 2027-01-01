#include "tes4index.hpp"

#include "cellindex.hpp"
#include "interior.hpp"
#include "worldcontent.hpp"

#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>

#include <components/esm4/loadachr.hpp>
#include <components/esm4/loadligh.hpp>
#include <components/esm4/loadpgrd.hpp>
#include <components/esm4/model.hpp>
#include <components/esm4/reader.hpp>
#include <components/files/openfile.hpp>
#include <components/misc/strings/lower.hpp>
#include <components/sceneutil/lightcommon.hpp>
#include <components/toutf8/toutf8.hpp>

namespace EsmLoader
{
    namespace
    {
        using LuaV2::Kind;
        constexpr std::pair<std::string_view, Kind> itemKinds[] = {
            { "ARMO", Kind::Armor }, { "CLOT", Kind::Clothing }, { "WEAP", Kind::Weapon },
            { "AMMO", Kind::Miscellaneous }, { "MISC", Kind::Miscellaneous }, { "INGR", Kind::Ingredient },
            { "KEYM", Kind::Miscellaneous }, { "LIGH", Kind::Light }, { "ALCH", Kind::Potion },
            { "APPA", Kind::Apparatus }, { "BOOK", Kind::Book }, { "SGST", Kind::Miscellaneous },
            { "SLGM", Kind::Miscellaneous },
        };

        std::optional<LuaV2::ObjectState> inventoryObject(const LuaV2::RecordDefinition& record)
        {
            const auto type = record.mType->mCollection;
            LuaV2::ObjectState state{ .mKind = Kind::Container, .mName = record.mName,
                .mRecord = "record:" + record.mId, .mModel = record.mModel };
            if (type == "CONT")
                return state;
            for (const auto& [tag, kind] : itemKinds)
            {
                if (tag != type)
                    continue;
                if (kind == Kind::Light
                    && !(static_cast<int>(std::get<double>(record.mFields.at("Flags"))) & ESM4::Light::Carryable))
                    return {};
                const auto weight = record.mFields.find("Weight");
                const auto mass = weight == record.mFields.end() ? 0. : std::get<double>(weight->second);
                state.mKind = kind;
                state.mStack = LuaV2::ItemStack{ .mWeight = std::isfinite(mass) && mass > 0 ? float(mass) : 0.f };
                return state;
            }
            return {};
        }

        // Each streaming request owns its readers. The shared index never seeks a live client or server stream.
        class CellReader
        {
            const Tes4Index& mIndex;
            ToUTF8::Utf8Encoder mEncoder{ ToUTF8::WINDOWS_1252 };
            std::map<std::size_t, std::unique_ptr<ESM4::Reader>> mReaders;

        public:
            explicit CellReader(const Tes4Index& index)
                : mIndex(index)
            {
            }

            ESM4::Reader& seek(ESM::FormId id, const Tes4Location& location)
            {
                const auto& path = mIndex.mFiles.at(location.mFile);
                auto& reader = mReaders[location.mFile];
                if (!reader)
                {
                    reader = std::make_unique<ESM4::Reader>(
                        Files::openBinaryInputFileStream(path), path, nullptr, &mEncoder.getStatelessEncoder());
                    reader->setModIndex(static_cast<std::uint32_t>(location.mFile));
                    reader->updateModIndices(mIndex.mIndices);
                }
                auto context = reader->getContext();
                context.filePos = location.mOffset;
                context.fileRead = location.mOffset;
                context.currCell = location.mCell;
                if (!reader->restoreContext(context) || reader->getFormIdFromHeader() != id
                    || reader->hdr().record.typeId != location.mType)
                    throw std::runtime_error("TES4 reference changed after indexing: " + mIndex.key(id));
                reader->getRecordData();
                return *reader;
            }

            std::shared_ptr<const Navigation::PathNetwork> pathgrid(ESM::FormId id, const Tes4Location& location)
            {
                ESM4::Pathgrid grid{};
                grid.load(seek(id, location));
                auto result = std::make_shared<Navigation::PathNetwork>();
                for (const auto& node : grid.mNodes)
                {
                    if (!(std::abs(node.x) < 1e8 && std::abs(node.y) < 1e8 && std::abs(node.z) < 1e8))
                        throw std::runtime_error("Invalid navigation point in " + mIndex.key(id));
                    result->mPoints.emplace_back(node.x, node.y, node.z);
                }
                for (const auto& link : grid.mLinks)
                {
                    const auto start = static_cast<std::size_t>(link.startNode);
                    const auto end = static_cast<std::size_t>(link.endNode);
                    if (start >= grid.mNodes.size() || end >= grid.mNodes.size())
                        throw std::runtime_error("Invalid navigation link in " + mIndex.key(id));
                    result->mEdges.push_back({ start, end });
                }
                for (const auto& object : grid.mObjects)
                    for (const auto index : object.linkedNodes)
                        if (index >= 0 && static_cast<std::size_t>(index) < grid.mNodes.size())
                            result->mLinks[object.object.toUint32()].push_back(index);
                return result;
            }

            ESM4::Reference read(ESM::FormId id, const Tes4Location& location)
            {
                auto* reader = &seek(id, location);
                ESM4::Reference ref{};
                if (location.mType == ESM4::REC_REFR)
                    ref.load(*reader);
                else
                {
                    ESM4::ActorCharacter actor{};
                    actor.load(*reader);
                    ref.mId = actor.mId;
                    ref.mParent = actor.mParent;
                    ref.mFlags = actor.mFlags;
                    ref.mGameFormat = reader->gameFormat();
                    ref.mEditorId = std::move(actor.mEditorId);
                    ref.mFullName = std::move(actor.mFullName);
                    ref.mBaseObj = actor.mBaseObj;
                    ref.mPos = actor.mPos;
                    ref.mScale = actor.mScale;
                    ref.mOwner = actor.mOwner;
                    ref.mGlobal = actor.mGlobal;
                    ref.mEsp = actor.mEsp;
                    ref.mCount = actor.mCount;
                }
                return ref;
            }

            LuaV2::EnableLink enableLink(const ESM4::Reference& ref)
            {
                auto parent = ref.mEsp;
                std::uint32_t root = 0;
                bool enabled = !(ref.mFlags & ESM4::Rec_Disabled);
                bool invert = false;
                std::set<ESM::FormId> visited;
                while (parent.parent.mIndex)
                {
                    if (!visited.insert(parent.parent).second)
                        throw std::runtime_error("Cyclic TES4 enable parent for " + mIndex.key(ref.mId));
                    const auto it = mIndex.mLocations.find(parent.parent);
                    if (it == mIndex.mLocations.end() || it->second.mDeleted || it->second.mType == ESM4::REC_PGRD)
                        throw std::runtime_error(
                            "Invalid enable parent " + mIndex.key(parent.parent) + " for " + mIndex.key(ref.mId));
                    invert ^= (parent.flags & ESM4::EnableParent::Flag_Inversed) != 0;
                    root = parent.parent.toUint32();
                    const auto source = read(it->first, it->second);
                    enabled = !(source.mFlags & ESM4::Rec_Disabled);
                    parent = source.mEsp;
                }
                return { root, invert, enabled == invert };
            }

            void addDoor(CellContent& cell, const ESM4::Reference& ref, const LuaV2::RecordDefinition& base)
            {
                const auto id = ref.mId.toUint32();
                const auto record = "record:" + base.mId;
                cell.mDoorRecords.try_emplace(record,
                    LuaV2::ObjectState{ .mId = record,
                        .mKind = LuaV2::Kind::Record,
                        .mName = base.mName,
                        .mModel = base.mModel,
                        .mAttributes = base.mFields });
                auto& door = cell.mDoors[id];
                door = { .mId = std::to_string(id),
                    .mKind = LuaV2::Kind::Door,
                    .mName = base.mName,
                    .mParent = "cell:" + cell.mCellName,
                    .mRecord = record,
                    .mPosition = { ref.mPos.pos[0], ref.mPos.pos[1], ref.mPos.pos[2] },
                    .mRotation = { ref.mPos.rot[0], ref.mPos.rot[1], ref.mPos.rot[2] },
                    .mNetworkId = id };
                door.mAttributes["ReferenceId"] = mIndex.key(ref.mId);
                if (ref.mIsLocked)
                {
                    door.mAttributes["Locked"] = true;
                    door.mAttributes["LockLevel"] = double(ref.mLockLevel);
                }
                if (ref.mKey.mIndex)
                    door.mAttributes["KeyId"] = mIndex.key(ref.mKey);
                if (ref.mOwner.mIndex)
                    door.mAttributes["OwnerId"] = mIndex.key(ref.mOwner);
                if (base.mFields.contains("ScriptId"))
                    door.mAttributes["Scripted"] = true;
                const auto target = ref.mDoor.destDoor;
                if (!target.mIndex)
                    return;
                const auto it = mIndex.mLocations.find(target);
                if (it == mIndex.mLocations.end() || it->second.mDeleted || it->second.mType != ESM4::REC_REFR)
                    throw std::runtime_error(
                        "Broken TES4 XTEL from " + mIndex.key(ref.mId) + " to " + mIndex.key(target));
                const auto dest = mIndex.mInteriors.find(it->second.mCell);
                const auto targetRef = read(target, it->second);
                if (!targetRef.mBaseObj.mIndex || !mIndex.mRecords->find(mIndex.key(targetRef.mBaseObj), "DOOR"))
                    throw std::runtime_error("TES4 XTEL does not point to a door: " + mIndex.key(target));
                door.mAttributes["Teleport"] = true;
                if (dest == mIndex.mInteriors.end())
                {
                    door.mAttributes["UnsupportedDestination"] = true;
                    return;
                }
                const auto& name = dest->second.mEditorId;
                door.mAttributes["DestinationCellId"] = name;
                const auto& pose = ref.mDoor.destPos;
                door.mAttributes["DestinationX"] = double(pose.pos[0]);
                door.mAttributes["DestinationY"] = double(pose.pos[1]);
                door.mAttributes["DestinationZ"] = double(pose.pos[2]);
                door.mAttributes["DestinationYaw"] = double(pose.rot[2]);
                cell.mPortals[id] = { name, { pose.pos[0], pose.pos[1], pose.pos[2] }, pose.rot[2], true };
            }
        };
    }

    std::optional<LuaV2::ReferenceSnapshot> Tes4Index::readPlacement(ESM::FormId id) const
    {
        const auto it = mLocations.find(id);
        if (it == mLocations.end() || it->second.mDeleted || it->second.mType == ESM4::REC_PGRD)
            return {};
        const auto parent = it->second.mCell;
        std::string cell;
        std::string space;
        if (const auto interior = mInteriors.find(parent); interior != mInteriors.end())
            space = cell = "cell:" + interior->second.mEditorId;
        else if (const auto world = mExteriorWorlds.find(parent); world != mExteriorWorlds.end())
        {
            cell = "cell:" + key(parent);
            space = "world:" + key(world->second);
        }
        else
            return {};

        CellReader reader(*this);
        const auto ref = reader.read(id, it->second);
        if (!ref.mBaseObj.mIndex)
            return {};
        const auto link = reader.enableLink(ref);
        LuaV2::ReferenceSnapshot result{ std::to_string(id.toUint32()), key(ref.mBaseObj), cell, space,
            { ref.mPos.pos[0], ref.mPos.pos[1], ref.mPos.pos[2] },
            { ref.mPos.rot[0], ref.mPos.rot[1], ref.mPos.rot[2] }, link.mDisabled, false, link };
        if (it->second.mType == ESM4::REC_ACHR || it->second.mType == ESM4::REC_ACRE)
            if (const auto* base = mRecords->find(result.mRecord); base && base->mType->isA("ActorRecord"))
            {
                const bool dead = (ref.mFlags & ESM4::Rec_StartDead) != 0;
                result.mActorLife = LuaV2::ActorLife{ dead, dead ? 0.0 : std::get<double>(base->mFields.at("BaseHealth")) };
            }
        return result;
    }

    CellContent Tes4Index::readCell(std::string_view name) const
    {
        const auto found = mCells.find(Misc::StringUtils::lowerCase(name));
        if (found == mCells.end())
            throw std::runtime_error("Unknown TES4 interior: " + std::string(name));
        const auto& interior = mInteriors.at(found->second);
        auto data = std::make_shared<Tes4Cell>();
        data->mKey = key(found->second);
        data->mDisplayName = interior.mName;
        data->mLighting = interior.mLighting;
        CellContent cell;
        cell.mTes4 = data;
        cell.mCellName = interior.mEditorId;
        cell.mWaterLevel = interior.mWater;
        CellReader reader(*this);
        for (const auto id : interior.mChildren)
        {
            const auto& location = mLocations.at(id);
            if (location.mType == ESM4::REC_PGRD)
            {
                if (!location.mDeleted)
                {
                    ++data->mOtherChildren[location.mType];
                    cell.mPathgrid = reader.pathgrid(id, location);
                }
                continue;
            }
            auto& item = data->mReferences.emplace_back();
            item.mKey = key(id);
            item.mType = location.mType;
            if (location.mDeleted)
            {
                item.mDisposition = Tes4Disposition::Deleted;
                item.mReference.mId = id;
                continue;
            }
            auto& ref = item.mReference;
            ref = reader.read(id, location);
            if (ref.mBaseObj.mIndex)
                item.mBaseKey = key(ref.mBaseObj);
            const auto* base = mRecords->find(item.mBaseKey);
            if (base)
                item.mBaseType = base->mType->mCollection;
            else if (const auto it = mUnsupportedBases.find(ref.mBaseObj); it != mUnsupportedBases.end())
                item.mBaseType = ESM::printName(it->second);
            // Keep the model and collision available for later scripted enable changes.
            const auto link = reader.enableLink(ref);
            if (link.mRoot || link.mDisabled)
                cell.mEnableLinks.emplace(id.toUint32(), link);
            if (location.mType != ESM4::REC_REFR)
            {
                item.mDisposition = Tes4Disposition::Actor;
                if (base && base->mType->isA("ActorRecord"))
                {
                    LuaV2::ObjectState actor{ .mId = std::to_string(id.toUint32()),
                        .mKind = location.mType == ESM4::REC_ACHR ? LuaV2::Kind::NPC : LuaV2::Kind::Creature,
                        .mName = base->mName,
                        .mParent = "cell:" + cell.mCellName,
                        .mRecord = "record:" + item.mBaseKey,
                        .mPosition = { ref.mPos.pos[0], ref.mPos.pos[1], ref.mPos.pos[2] },
                        .mRotation = { ref.mPos.rot[0], ref.mPos.rot[1], ref.mPos.rot[2] },
                        .mNetworkId = id.toUint32() };
                    if (std::isfinite(ref.mScale) && ref.mScale > 0 && ref.mScale != 1)
                        actor.mAttributes["Scale"] = double(ref.mScale);
                    if (ref.mFlags & ESM4::Rec_StartDead)
                    {
                        actor.mAttributes["Dead"] = true;
                        actor.mAttributes["Health"] = 0.0;
                    }
                    actor.mAttributes["ReferenceId"] = item.mKey;
                    actor.mAttributes["EditorId"] = ref.mEditorId;
                    cell.mObjects.push_back(std::move(actor));
                }
            }
            else if (!base && !item.mBaseType.empty())
                item.mDisposition = Tes4Disposition::Unsupported;
            else if (!base)
                item.mDisposition = Tes4Disposition::MissingBase;
            else if (ref.mIsMapMarker || ESM4::isMarkerModel(base->mModel))
                item.mDisposition = Tes4Disposition::Marker;
            else if (ESM4::isLodModel(base->mModel))
                item.mDisposition = Tes4Disposition::Lod;
            else
            {
                if (base->mType->mCollection == "DOOR")
                {
                    reader.addDoor(cell, ref, *base);
                    if (const auto it = mMechanisms.find("Door"); it != mMechanisms.end())
                        cell.mMechanisms.emplace(id.toUint32(), it->second);
                }
                else
                    cell.mScenery.push_back({ id.toUint32(), ESM::RefId::stringRefId(base->mId), ref.mPos });
                if (item.mBaseType == "ACTI")
                {
                    const auto placement = id.toUint32();
                    auto& activator = cell.mActivators[placement];
                    activator = cell.scenery(placement, *mRecords).value();
                    activator.mAttributes["ReferenceId"] = item.mKey;
                    if (ref.mOwner.mIndex)
                        activator.mAttributes["OwnerId"] = key(ref.mOwner);
                    if (base->mFields.contains("ScriptId"))
                        activator.mAttributes["Scripted"] = true;
                    if (const auto track = mMechanisms.find("Activator"); track != mMechanisms.end())
                        cell.mMechanisms.emplace(placement, track->second);
                }
                else if (auto object = inventoryObject(*base))
                {
                    object->mId = std::to_string(id.toUint32());
                    object->mNetworkId = id.toUint32();
                    object->mParent = "cell:" + cell.mCellName;
                    object->mPosition = { ref.mPos.pos[0], ref.mPos.pos[1], ref.mPos.pos[2] };
                    object->mRotation = { ref.mPos.rot[0], ref.mPos.rot[1], ref.mPos.rot[2] };
                    object->mAttributes["ReferenceId"] = item.mKey;
                    if (base->mFields.contains("ScriptId"))
                        object->mAttributes["Scripted"] = true;
                    if (ref.mOwner.mIndex)
                        object->mAttributes["OwnerId"] = key(ref.mOwner);
                    if (object->mStack)
                        object->mStack->mCount = std::max(1, ref.mCount);
                    else if (ref.mLockLevel > 0)
                        object->mAttributes["Locked"] = true;
                    cell.mObjects.push_back(std::move(*object));
                }
                else if (item.mBaseType != "DOOR" && base->mFields.contains("ScriptId"))
                {
                    // Scripted scenery must exist before the first simulation tick,
                    // even when nothing has requested its collision or activation handle.
                    cell.mObjects.push_back(cell.scenery(id.toUint32(), *mRecords).value());
                }
                if (base->mModel.empty())
                    item.mDisposition = Tes4Disposition::NoModel;
                else
                {
                    item.mDisposition = Tes4Disposition::Placed;
                    cell.mPlacements.push_back({ id.toUint32(), VFS::Path::Normalized(base->mModel), ref.mPos,
                        ref.mScale, (ref.mFlags & ESM4::Rec_NoHavok) != 0 });
                }
            }
        }
        return cell;
    }

    Interior describeInterior(const CellContent& cell, const LuaV2::RecordCatalog& records)
    {
        if (!cell.mTes4)
            throw std::invalid_argument("No interior lighting data for " + cell.mCellName);
        const auto color = [](std::uint32_t rgb) -> Render::Color {
            return { (rgb & 255) / 255.f, ((rgb >> 8) & 255) / 255.f, ((rgb >> 16) & 255) / 255.f, 1.f };
        };
        const auto& lights = cell.mTes4->mLighting;
        Interior result{ color(lights.ambient), color(lights.directional), color(lights.fogColor), lights.fogNear,
            lights.fogFar, static_cast<float>(lights.rotationXY), static_cast<float>(lights.rotationZ), {}, lights.fogClipDist,
            lights.fogDirFade };
        // Model-less lights have no render placement, but still illuminate the cell.
        for (const auto& item : cell.mTes4->mReferences)
        {
            if (item.mBaseType != "LIGH"
                || (item.mDisposition != Tes4Disposition::Placed && item.mDisposition != Tes4Disposition::NoModel))
                continue;
            const auto& base = *records.find(item.mBaseKey, "LIGH");
            const auto& fields = base.mFields;
            ESM4::Light light{};
            light.mData.colour = static_cast<std::uint32_t>(std::get<double>(fields.at("Color")));
            light.mData.radius = static_cast<std::uint32_t>(std::get<double>(fields.at("Radius")));
            light.mData.flags = static_cast<std::int32_t>(std::get<double>(fields.at("Flags")));
            const auto parameter = [&](const char* key, float fallback, float maximum) {
                const float value = static_cast<float>(std::get<double>(fields.at(key)));
                return std::isfinite(value) ? std::clamp(value, 0.f, maximum) : fallback;
            };
            // A shadowed spot can be authored without the ordinary spot bit.
            const bool shadow = (light.mData.flags & ESM4::Light::SpotShadow) != 0;
            const bool spot = shadow || (light.mData.flags & ESM4::Light::SpotLight) != 0;
            const float degrees = parameter("FieldOfView", 90, 179);
            result.mLights.push_back({ item.mReference.mId.toUint32(), item.mReference.mPos,
                SceneUtil::LightCommon(light), base.mModel, item.mBaseKey, item.mReference.mScale,
                parameter("Fade", 1, 100), parameter("Falloff", 1, 128),
                spot ? (degrees > 0 ? degrees : 90.f) : 0.f, shadow });
        }
        return result;
    }

    WorldContent loadTes4World(std::shared_ptr<const Tes4Index> index, std::string_view cell,
        std::span<const std::string> additional, std::string_view fallback)
    {
        auto catalog = std::make_shared<CellIndex>();
        catalog->mTes4 = std::move(index);
        WorldContent result;
        result.mRecords = catalog->mTes4->mRecords;
        result.mIndex = catalog;
        // Index prototypes once, after plugin overrides. Live stacks are allocated
        // lazily for active actors by the same inventory system as other formats.
        for (const auto& [type, kind] : itemKinds)
            for (const auto& [id, item] : result.mRecords->collection(type))
                if (auto prototype = inventoryObject(item))
                {
                    const auto key = "record:" + id;
                    if (item.mFields.contains("ScriptId"))
                        result.mInventory.mDistinctRecords.insert(key);
                    result.mInventory.mRecords.emplace(key, std::move(*prototype));
                }
        for (const auto* type : { "NPC_", "CREA", "CONT", "LVLI" })
            for (const auto& [id, actor] : result.mRecords->collection(type))
            {
                auto& contents = result.mInventory.mContents["record:" + id];
                if (actor.mType->mCollection == "LVLI")
                {
                    contents.mLeveled = true;
                    contents.mEach = std::get<bool>(actor.mFields.at("Each"));
                    contents.mAllLevels = std::get<bool>(actor.mFields.at("AllLevels"));
                    contents.mChanceNone = static_cast<unsigned>(std::get<double>(actor.mFields.at("ChanceNone")));
                }
                for (const auto& entry : actor.mRows.at("Contents"))
                {
                    const auto count = std::abs(std::get<double>(entry.at("Count")));
                    if (count > 0 && count <= INT32_MAX)
                        contents.mEntries.push_back({ "record:" + std::get<std::string>(entry.at("RecordId")),
                            static_cast<std::uint32_t>(count),
                            contents.mLeveled ? static_cast<unsigned>(std::get<double>(entry.at("Level"))) : 1u });
                }
            }
        if (!fallback.empty() && !result.resolveCell(cell))
            cell = fallback;
        static_cast<CellContent&>(result) = result.readCell(cell);
        for (const auto& name : additional)
        {
            const auto resolved = result.resolveCell(name);
            if (!resolved && !fallback.empty())
                continue;
            if (!resolved)
                throw std::runtime_error("Unknown additional TES4 interior: " + name);
            if (*resolved != result.mCellName)
                result.mAdditionalCells.try_emplace(cellKey(*resolved), result.readCell(*resolved));
        }
        const auto collect = [&](CellContent& region) {
            for (auto& actor : region.mObjects)
                result.mInventory.mPlaced.push_back(std::move(actor));
            region.mObjects.clear();
        };
        collect(result);
        for (auto& [key, region] : result.mAdditionalCells)
            collect(region);
        return result;
    }
}
