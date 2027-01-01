#include "worldcontent.hpp"
#include "tes3pathgrid.hpp"

#include "actorrecords.hpp"
#include "cellindex.hpp"
#include "inventory.hpp"
#include "recordloader.hpp"
#include "tes4index.hpp"

#include <algorithm>
#include <map>
#include <stdexcept>

#include <components/esm/attr.hpp>
#include <components/esm/format.hpp>
#include <components/esm3/esmreader.hpp>
#include <components/esm3/loadacti.hpp>
#include <components/esm3/loadbody.hpp>
#include <components/esm3/loadbsgn.hpp>
#include <components/esm3/loadcell.hpp>
#include <components/esm3/loadclas.hpp>
#include <components/esm3/loadcont.hpp>
#include <components/esm3/loaddoor.hpp>
#include <components/esm3/loadglob.hpp>
#include <components/esm3/loadland.hpp>
#include <components/esm3/loadnpc.hpp>
#include <components/esm3/loadrace.hpp>
#include <components/esm3/loadscpt.hpp>
#include <components/esm3/loadskil.hpp>
#include <components/esm3/loadsscr.hpp>
#include <components/esm3/loadstat.hpp>
#include <components/esm3/readerscache.hpp>
#include <components/files/conversion.hpp>
#include <components/files/openfile.hpp>
#include <components/misc/coordinateconverter.hpp>
#include <components/misc/strings/algorithm.hpp>

namespace EsmLoader
{
    WorldContent loadWorldContent(std::span<const std::filesystem::path> content, std::string_view cellName,
        std::span<const std::string> additional, bool normaliseRaceSpeed,
        const std::function<void(std::size_t, float)>& progress, std::string_view fallbackCell,
        const std::function<void(std::size_t, float)>& recordProgress)
    {
        if (content.empty() || content.size() > 255)
            throw std::runtime_error("Select between 1 and 255 content files");
        if (auto index = loadTes4Index(content, recordProgress))
        {
            if (progress)
                progress(0, 0.f);
            return loadTes4World(std::move(index), cellName, additional, fallbackCell);
        }
        auto catalog = std::make_shared<CellIndex>();
        ToUTF8::Utf8Encoder encoder(ToUTF8::WINDOWS_1252);
        auto& models = catalog->mModels;
        auto& doorRecords = catalog->mDoors;
        ESM::ReadersCache readers;
        const auto requestedCell = cellKey(cellName);
        ActorRecords actors;
        WorldContent result;
        result.mRecords = loadRecords(content, recordProgress);
        result.mIndex = catalog;
        auto& scripts = result.mScripts;
        const auto keyOf = [](const ESM::RefId& id) {
            return Misc::StringUtils::lowerCase(id.serializeText());
        };
        const auto readOption = [&](std::string type, const auto& record, bool deleted) {
            auto& choices = scripts.mOptions[type];
            const auto key = keyOf(record.mId);
            if (deleted)
                choices.erase(key);
            else
                choices[key] = record.mName;
        };
        result.mCellName = cellName;
        std::map<ESM::RefId, CellContent*> cells{ { requestedCell, &result } };
        for (const auto& name : additional)
        {
            const auto id = cellKey(name);
            if (name.empty() || cells.contains(id))
                throw std::runtime_error("Empty or duplicate interior: " + name);
            auto& cell = result.mAdditionalCells[id];
            cell.mCellName = name;
            cells[id] = &cell;
        }
        for (std::size_t index = 0; index < content.size(); ++index)
        {
            const auto& path = content[index];
            if (Misc::StringUtils::ciEqual(Files::pathToUnicodeString(path.extension()), ".nscripts"))
                continue;
            auto stream = Files::openBinaryInputFileStream(path);
            if (ESM::readFormat(*stream) != ESM::Format::Tes3)
                throw std::runtime_error("Mixed TES3 and TES4 world content is unsupported");
            stream->seekg(0);
            auto item = readers.get(index);
            auto& reader = *item;
            reader.setEncoder(&encoder);
            reader.open(std::move(stream), path);
            reader.setIndex(static_cast<int>(index));
            reader.resolveParentFileIndices(readers);
            for (std::size_t master = 0; master < reader.getGameFiles().size(); ++master)
            {
                if (reader.getParentFileIndices()[master] == reader.getIndex())
                    throw std::runtime_error("Missing or out-of-order master " + reader.getGameFiles()[master].name
                        + " for " + Files::pathToUnicodeString(path));
            }

            ESM::Dialogue* topic = nullptr;
            std::size_t records = 0;
            while (reader.hasMoreRecs())
            {
                if (progress && records++ % 512 == 0)
                    progress(index, static_cast<float>(reader.getFileOffset()) / reader.getFileSize());
                const auto name = reader.getRecName();
                reader.getRecHeader();
                bool deleted = false;
                const auto readModel = [&](auto& record) {
                    record.load(reader, deleted);
                    scripts.mRecords.insert(keyOf(record.mId));
                    if constexpr (requires { record.mScript; })
                    {
                        const auto id = keyOf(record.mId);
                        if (deleted || record.mScript.empty())
                            scripts.mAttachments.erase(id);
                        else
                            scripts.mAttachments[id] = keyOf(record.mScript);
                    }
                    if (deleted || record.mModel.empty())
                        models.erase(record.mId);
                    else
                        models.insert_or_assign(record.mId, record.mModel.getNormalized());
                };
                if (name == "DIAL")
                {
                    ESM::Dialogue record;
                    record.load(reader, deleted);
                    topic = nullptr;
                    if (deleted)
                        result.mDialogues.erase(record.mId);
                    else if (record.mType == ESM::Dialogue::Greeting || record.mType == ESM::Dialogue::Topic
                        || record.mType == ESM::Dialogue::Journal
                        || record.mType == ESM::Dialogue::Voice || record.mType == ESM::Dialogue::Persuasion)
                    {
                        topic = &result.mDialogues[record.mId];
                        topic->mType = record.mType;
                        topic->mId = record.mId;
                        topic->mStringId = std::move(record.mStringId);
                    }
                    continue;
                }
                if (name == "INFO" && topic)
                {
                    topic->readInfo(reader);
                    continue;
                }
                topic = nullptr;
                if (name == "SCPT")
                {
                    ESM::Script script;
                    script.load(reader, deleted);
                    if (deleted)
                        scripts.mScripts.erase(keyOf(script.mId));
                    else
                        scripts.mScripts[keyOf(script.mId)] = std::move(script.mScriptText);
                }
                else if (name == "GLOB")
                {
                    ESM::Global global;
                    global.load(reader, deleted);
                    const auto key = keyOf(global.mId);
                    if (deleted)
                        scripts.mGlobals.erase(key);
                    else
                    {
                        const auto type = global.mValue.getType();
                        scripts.mGlobals[key] = { type == ESM::VT_Float ? 'f' : type == ESM::VT_Short ? 's' : 'l',
                            type == ESM::VT_Float ? double(global.mValue.getFloat()) : double(global.mValue.getInteger()) };
                    }
                }
                else if (name == "SSCR")
                {
                    ESM::StartScript start;
                    start.load(reader, deleted);
                    if (deleted)
                        scripts.mStartScripts.erase(keyOf(start.mId));
                    else
                        scripts.mStartScripts.insert(keyOf(start.mId));
                }
                else if (name == "BODY")
                {
                    ESM::BodyPart part;
                    part.load(reader, deleted);
                    const auto key = keyOf(part.mId);
                    if (deleted || !ESM::isPlayableAppearancePart(part))
                        scripts.mBodyParts.erase(key);
                    else
                        scripts.mBodyParts[key] = { keyOf(part.mRace), bool(part.mData.mFlags & ESM::BodyPart::BPF_Female),
                            part.mData.mPart == ESM::BodyPart::MP_Hair };
                }
                else if (name == "RACE")
                {
                    ESM::Race race;
                    race.load(reader, deleted);
                    if (deleted)
                        actors.mRaces.erase(race.mId);
                    else
                        actors.mRaces[race.mId] = race;
                    if (!deleted && (race.mData.mFlags & ESM::Race::Beast))
                        catalog->mBeastRaces.insert(race.mId);
                    else
                        catalog->mBeastRaces.erase(race.mId);
                    readOption("Race", race, deleted || !(race.mData.mFlags & ESM::Race::Playable));
                }
                else if (name == "BSGN")
                {
                    ESM::BirthSign sign;
                    sign.load(reader, deleted);
                    readOption("BirthSign", sign, deleted);
                }
                else if (name == "STAT")
                {
                    ESM::Static record;
                    readModel(record);
                }
                else if (name == "CONT")
                {
                    ESM::Container record;
                    readModel(record);
                    readContainer(result.mInventory, record, deleted);
                }
                else if (name == "ACTI")
                {
                    ESM::Activator record;
                    readModel(record);
                    const auto key = "record:" + keyOf(record.mId);
                    result.mInventory.mRecords.erase(key);
                    if (!deleted && !record.mScript.empty())
                        result.mInventory.mRecords[key] = { .mKind = LuaV2::Kind::Activator, .mName = record.mName,
                            .mRecord = key, .mModel = std::string(record.mModel.getOriginal()) };
                }
                else if (name == "SKIL")
                {
                    ESM::Skill skill;
                    skill.load(reader, deleted);
                    auto& order = result.mInventory.mSkillOrder;
                    if (deleted)
                    {
                        actors.mSkills.erase(skill.mId);
                        std::erase(order, skill.mId.getRefIdString());
                    }
                    else if (actors.mSkills.insert_or_assign(skill.mId, skill).second)
                        order.push_back(skill.mId.getRefIdString());
                }
                else if (name == "CLAS")
                {
                    ESM::Class record;
                    record.load(reader, deleted);
                    readOption("Class", record, deleted || !record.mData.mIsPlayable);
                    const auto key = "class:" + keyOf(record.mId);
                    result.mInventory.mCombatStats.erase(key);
                    if (deleted)
                        actors.mClasses.erase(record.mId);
                    else
                    {
                        actors.mClasses[record.mId] = record;
                        auto& stats = result.mInventory.mCombatStats[key];
                        stats["Specialization"] = double(record.mData.mSpecialization);
                        for (const auto& attribute : record.mData.mAttribute)
                            stats["Favorite" + attribute.getRefIdString()] = true;
                        for (const auto& skill : record.mData.mMajorSkills)
                            stats["Major" + skill.getRefIdString()] = true;
                        for (const auto& skill : record.mData.mMinorSkills)
                            stats["Minor" + skill.getRefIdString()] = true;
                    }
                }
                else if (name == "NPC_")
                {
                    ESM::NPC record;
                    record.load(reader, deleted);
                    readNpc(result.mInventory, record, deleted);
                    if (deleted || record.mScript.empty())
                        scripts.mAttachments.erase(keyOf(record.mId));
                    else
                        scripts.mAttachments[keyOf(record.mId)] = keyOf(record.mScript);
                    if (deleted)
                        actors.mNpcs.erase(record.mId);
                    else
                        actors.mNpcs[record.mId]
                            = { record.isMale(), bool(record.mFlags & ESM::NPC::Autocalc), record.mNpdt.mLevel };
                    if (record.mId != ESM::RefId::stringRefId("player"))
                        continue;
                    result.mPlayerAttributes.clear();
                    if (!deleted && record.mNpdtType == ESM::NPC::NPC_DEFAULT)
                    {
                        result.mPlayerAttributes["MaxFatigue"] = std::max<int>(1, record.mNpdt.mFatigue);
                        result.mPlayerAttributes["Endurance"] = record.mNpdt.mAttributes.at(ESM::Attribute::Endurance);
                        result.mPlayerAttributes["Strength"] = record.mNpdt.mAttributes.at(ESM::Attribute::Strength);
                        result.mPlayerAttributes["Speed"] = record.mNpdt.mAttributes.at(ESM::Attribute::Speed);
                        result.mPlayerAttributes["Athletics"] = record.mNpdt.mSkills.at(ESM::Skill::Athletics);
                        result.mPlayerAttributes["Acrobatics"] = record.mNpdt.mSkills.at(ESM::Skill::Acrobatics);
                    }
                }
                else if (name == "GMST")
                {
                    ESM::GameSetting setting;
                    setting.load(reader, deleted);
                    result.mSettings.insert_or_assign(setting.mId, std::move(setting));
                }
                else if (name == "DOOR")
                {
                    ESM::Door door;
                    readModel(door);
                    if (deleted)
                        doorRecords.erase(door.mId);
                    else
                        doorRecords.insert_or_assign(door.mId, door);
                }
                else if (name == "PGRD")
                {
                    auto grid = std::make_shared<ESM::Pathgrid>();
                    grid->load(reader, deleted);
                    const auto& data = grid->mData;
                    // TES3 also names exterior grids after the cell or region. Match the native store at (0,0).
                    const bool interior = data.mX == 0 && data.mY == 0 && catalog->mCells.contains(grid->mCell);
                    const auto key = interior ? grid->mCell : ESM::RefId::esm3ExteriorCell(data.mX, data.mY);
                    if (deleted || grid->mPoints.empty() || grid->mEdges.empty())
                        catalog->mPathgrids.erase(key);
                    else
                    {
                        // Neighbouring streamed cells share a single world-space navigation mesh.
                        if (!interior)
                        {
                            const Misc::CoordinateConverter converter(
                                data.mX * ESM::Land::REAL_SIZE, data.mY * ESM::Land::REAL_SIZE);
                            for (auto& point : grid->mPoints)
                                converter.toWorld(point);
                        }
                        catalog->mPathgrids.insert_or_assign(key, convertPathgrid(*grid));
                    }
                }
                else if (name == "LAND")
                {
                    ESM::Land land;
                    land.load(reader, deleted);
                    const auto key = ESM::RefId::esm3ExteriorCell(land.mX, land.mY);
                    if (deleted || !(land.mDataTypes & ESM::Land::DATA_VHGT))
                        catalog->mLand.erase(key);
                    else
                        catalog->mLand.insert_or_assign(key, std::move(land));
                }
                else if (name == "CELL")
                {
                    ESM::Cell cell;
                    cell.loadNameAndData(reader, deleted);
                    if (deleted)
                    {
                        catalog->mCells.erase(cell.mId);
                        reader.skipRecord();
                        continue;
                    }
                    cell.loadCell(reader, false);
                    auto& entry = catalog->mCells[cell.mId];
                    cell.mContextList = std::move(entry.mContextList);
                    cell.mContextList.push_back(reader.getContext());
                    entry = std::move(cell);

                    ESM::CellRef ref;
                    ESM::MovedCellRef move;
                    bool moved;
                    while (ESM::Cell::getNextRef(reader, ref, deleted, move, moved))
                    {
                        if (!ref.mRefNum.mIndex || ref.mRefNum.mIndex > 0xffffff)
                            continue;
                        const auto target = moved ? ESM::RefId::esm3ExteriorCell(move.mTarget[0], move.mTarget[1])
                                                  : entry.mId;
                        if (moved)
                            catalog->mMoves[ref.mRefNum] = { deleted ? ESM::RefId{} : target, ref };
                        else if (catalog->mMoves.contains(ref.mRefNum))
                            continue;
                        const auto id = ref.mRefNum.toUint32();
                        if (deleted)
                            catalog->mPlacements.erase(id);
                        else
                            catalog->mPlacements[id] = { target, ref.mRefID, ref.mPos };
                    }
                    reader.skipRecord();
                }
                else if (!readInventoryRecord(result.mInventory, reader, name, scripts))
                    reader.skipRecord();
            }
        }
        actors.apply(result.mInventory, normaliseRaceSpeed);

        for (const auto& [key, record] : result.mInventory.mRecords)
        {
            scripts.mRecords.insert(Misc::StringUtils::lowerCase(key.substr(7)));
            if (record.mKind == LuaV2::Kind::NPC)
            {
                // Walking must account for equipment even before a player opens this inventory.
                // Do not roll leveled loot just to query movement speed.
                double weight = 0;
                for (const auto& item : result.mInventory.mContents.at(key).mEntries)
                {
                    const auto entry = result.mInventory.mRecords.find(item.mRecord);
                    if (entry != result.mInventory.mRecords.end() && entry->second.mStack)
                        weight += double(entry->second.mStack->mWeight) * item.mCount;
                }
                result.mInventory.mCombatStats[key]["BaseInventoryWeight"] = weight;
            }
            if (record.mStack && !record.mStack->mLegacy.mScript.empty())
                scripts.mAttachments[key.substr(7)] = Misc::StringUtils::lowerCase(record.mStack->mLegacy.mScript);
        }
        for (auto& [id, entry] : result.mDialogues)
            entry.setUp();

        for (const auto& [id, placement] : catalog->mPlacements)
            catalog->mByRecord[placement.mBase].push_back(id);
        for (auto& [base, ids] : catalog->mByRecord)
            std::ranges::sort(ids);

        // On resume the saved startup region may have belonged to a removed plugin.
        // Keep explicit new-game and server configuration errors fatal.
        if (!fallbackCell.empty())
        {
            for (auto it = cells.begin(); it != cells.end();)
            {
                if (it->first.getIf<ESM::ESM3ExteriorCellRefId>() || catalog->mCells.contains(it->first))
                    ++it;
                else if (it->second == &result)
                {
                    result.mCellName = fallbackCell;
                    ++it;
                }
                else
                {
                    result.mAdditionalCells.erase(it->first);
                    it = cells.erase(it);
                }
            }
            if (result.mCellName != cellName)
            {
                cells.erase(cellKey(fallbackCell));
                result.mAdditionalCells.erase(cellKey(fallbackCell));
            }
        }
        for (const auto& [id, cell] : cells)
        {
            *cell = result.readCell(cell->mCellName);
            for (auto& object : cell->mObjects)
                result.mInventory.mPlaced.push_back(std::move(object));
            cell->mObjects.clear();
        }
        return result;
    }
}
