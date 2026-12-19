#include "interiordoor.hpp"
#include <components/mwscript/runtime.hpp>
#include "inventory.hpp"

#include <cmath>
#include <components/esm3/dialoguecondition.hpp>
#include <components/esm3/loadland.hpp>
#include <components/esm3/loadbody.hpp>
#include <components/esm3/loadglob.hpp>
#include <components/esm3/loadscpt.hpp>
#include <components/esm3/loadsscr.hpp>
#include <components/esm3/loadrace.hpp>
#include <components/esm3/loadbsgn.hpp>
#include <components/esm3/loadregn.hpp>
#include <fstream>
#include <map>
#include <ranges>
#include <stdexcept>

#include <components/esm/attr.hpp>
#include <components/esm/format.hpp>
#include <components/esm3/esmreader.hpp>
#include <components/esm3/loadacti.hpp>
#include <components/esm3/loadcell.hpp>
#include <components/esm3/loadclas.hpp>
#include <components/esm3/loadcont.hpp>
#include <components/esm3/loaddoor.hpp>
#include <components/esm3/loadnpc.hpp>
#include <components/esm3/npcattributes.hpp>
#include <components/esm3/loadskil.hpp>
#include <components/esm3/loadstat.hpp>
#include <components/esm3/readerscache.hpp>
#include <components/files/conversion.hpp>
#include <components/files/openfile.hpp>
#include <components/misc/strings/algorithm.hpp>
#include <components/misc/coordinateconverter.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <set>
#include <deque>
#include <limits>

namespace EsmLoader
{
    LuaV2::World::VoiceLine Interior::voice(const LuaV2::ObjectPtr& speaker, MWScriptServer::Runtime& runtime,
        const LuaV2::ObjectPtr& player, std::string_view name, int roll) const
    {
        const auto topic = mDialogues.find(ESM::RefId::stringRefId(name));
        const auto& state = speaker->mState;
        if (!player || !state.mMorrowind || topic == mDialogues.end() || topic->second.mType != ESM::Dialogue::Voice)
            return {};
        const auto& data = *state.mMorrowind;
        const auto it = mInventory.mCombatStats.find(state.mRecord);
        const bool female = it != mInventory.mCombatStats.end() && it->second.contains("Female")
            && it->second.at("Female") == LuaV2::Value(true);
        for (const auto& info : topic->second.mInfo)
        {
            if (info.mSound.empty() || (state.mKind == LuaV2::Kind::Creature && info.mActor.empty())
                || (!info.mActor.empty() && info.mActor != ESM::RefId::stringRefId(state.mRecord.substr(7)))
                || (!info.mRace.empty() && info.mRace != ESM::RefId::stringRefId(data.mRace))
                || (!info.mClass.empty() && info.mClass != ESM::RefId::stringRefId(data.mClass))
                || (!info.mFaction.empty() && info.mFaction != ESM::RefId::stringRefId(data.mFaction))
                || (!info.mCell.empty() && !Misc::StringUtils::ciStartsWith(
                        std::string_view(state.mParent).substr(5), info.mCell.serializeText()))
                || (info.mData.mGender != ESM::DialInfo::NA && info.mData.mGender != int(female)))
                continue;
            if (std::ranges::all_of(info.mSelects,
                    [&](const auto& condition) { return runtime.matches(player, speaker, condition, roll); }))
                return { info.mSound, runtime.formatDialogue(player, speaker, info.mResponse) };
        }
        return {};
    }

    LuaV2::World::Responses Interior::responses(const LuaV2::ObjectState& target,
        MWScriptServer::Runtime* runtime, LuaV2::ObjectPtr player, std::optional<std::string_view> selected) const
    {
        LuaV2::World::Responses result;
        if (!target.mMorrowind)
            return result;
        const auto owner = runtime ? runtime->mWorld.find(target.mId) : nullptr;
        const auto& actor = *target.mMorrowind;
        const bool creature = target.mKind == LuaV2::Kind::Creature;
        const auto matches = [](const ESM::RefId& id, std::string_view value) {
            return id.empty() || Misc::StringUtils::ciEqual(id.serializeText(), value);
        };
        for (const auto& [id, topic] : mDialogues)
        {
            if (topic.mType == ESM::Dialogue::Voice)
                continue;
            const bool greeting = topic.mType == ESM::Dialogue::Greeting;
            if (greeting && result.contains(""))
                continue;
            for (const auto& info : topic.mInfo)
            {
                if ((creature && info.mActor.empty())
                    || !matches(info.mActor, std::string_view(target.mRecord).substr(7))
                    || !matches(info.mRace, actor.mRace) || !matches(info.mClass, actor.mClass)
                    || (info.mFactionLess ? !actor.mFaction.empty() : !matches(info.mFaction, actor.mFaction))
                    || info.mData.mRank > actor.mFactionRank || info.mData.mDisposition > actor.mBaseDisposition
                    || (!info.mCell.empty()
                        && !Misc::StringUtils::ciStartsWith(
                            std::string_view(target.mParent).substr(5), info.mCell.serializeText())))
                    continue;

                if (info.mData.mGender != ESM::DialInfo::NA)
                    continue;
                if (player && runtime && selected && *selected == (greeting ? "" : topic.mStringId))
                {
                    const auto source = runtime->mWorld.find(player->mState.mActor);
                    const bool answering = source->mPrivate.contains("DialogueChoice");
                    if (answering != std::ranges::any_of(info.mSelects, [](const auto& condition) {
                            return condition.mFunction == ESM::DialogueCondition::Function_Choice;
                        }))
                        continue;
                }
                if (!info.mPcFaction.empty() || info.mData.mPCrank != -1)
                {
                    if (!player || !runtime)
                        continue;
                    const auto source = runtime->mWorld.find(player->mState.mActor);
                    const auto& ranks = source->mMechanics["FactionRanks"];
                    const auto faction = Misc::StringUtils::lowerCase(
                        info.mPcFaction.empty() ? actor.mFaction : info.mPcFaction.serializeText());
                    if (!ranks.contains(faction) || std::get<double>(ranks.at(faction)) < info.mData.mPCrank)
                        continue;
                }
                if ((!runtime || !player) && (!info.mSelects.empty() || !info.mResultScript.empty()))
                    continue;
                if (!std::ranges::all_of(info.mSelects,
                        [&](const auto& condition) { return runtime->matches(player, owner, condition); }))
                    continue;
                if (info.mResponse.empty() || info.mResponse.size() > 2048 || topic.mStringId.size() > 256)
                    continue;
                const auto key = greeting ? std::string{} : topic.mStringId;
                auto response = runtime && selected && *selected == key
                    ? runtime->formatDialogue(player, owner, info.mResponse) : info.mResponse;
                if (selected && *selected == key && !info.mResultScript.empty()
                    && !runtime->result(player, owner, info.mResultScript))
                    return {};
                if (response.size() <= 2048)
                    result.emplace(key, std::move(response));
                break;
            }
        }
        return result;
    }

    // Keep reader offsets in plugin order. Only moved references need a cross-cell lookup.
    struct CellIndex
    {
        std::map<ESM::RefId, ESM::Cell> mCells;
        std::map<ESM::RefId, std::shared_ptr<const ESM::Pathgrid>> mPathgrids;
        std::map<ESM::FormId, std::pair<ESM::RefId, ESM::CellRef>> mMoves;
        std::map<ESM::RefId, ESM::Land> mLand;
        std::set<ESM::RefId> mBeastRaces;
        std::map<ESM::RefId, ESM::Region> mRegions;
        std::map<ESM::RefId, ESM::Door> mDoors;
        std::map<ESM::RefId, VFS::Path::Normalized> mModels;
    };

    static ESM::RefId cellKey(std::string_view name)
    {
        return name.starts_with("Esm3ExteriorCell:") ? ESM::RefId::deserializeText(name)
                                                     : ESM::RefId::stringRefId(name);
    }

    Interior loadInterior(std::span<const std::filesystem::path> content, std::string_view cellName,
        std::span<const std::string> additional, bool normaliseRaceSpeed,
        const std::function<void(std::size_t, float)>& progress)
    {
        if (content.empty() || content.size() > 255)
            throw std::runtime_error("Select between 1 and 255 content files");
        auto catalog = std::make_shared<CellIndex>();
        ToUTF8::Utf8Encoder encoder(ToUTF8::WINDOWS_1252);
        auto& regions = catalog->mRegions;
        auto& models = catalog->mModels;
        auto& doorRecords = catalog->mDoors;
        ESM::ReadersCache readers;
        const auto requestedCell = cellKey(cellName);
        struct NpcBase
        {
            bool mMale;
            bool mAutoCalc;
            int mLevel;
        };
        std::map<ESM::RefId, NpcBase> npcs;
        std::map<ESM::RefId, ESM::Class> classes;
        std::map<ESM::RefId, ESM::Race> races;
        std::map<ESM::RefId, ESM::Skill> skills;
        Interior result;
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
        std::map<ESM::RefId, InteriorCell*> cells{ { requestedCell, &result } };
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
                throw std::runtime_error("The headless door loader currently requires TES3 plugins");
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
                        || record.mType == ESM::Dialogue::Voice)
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
                        races.erase(race.mId);
                    else
                        races[race.mId] = race;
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
                    if (deleted)
                        skills.erase(skill.mId);
                    else
                        skills[skill.mId] = skill;
                }
                else if (name == "CLAS")
                {
                    ESM::Class record;
                    record.load(reader, deleted);
                    readOption("Class", record, deleted || !record.mData.mIsPlayable);
                    const auto key = "class:" + keyOf(record.mId);
                    result.mInventory.mCombatStats.erase(key);
                    if (deleted)
                        classes.erase(record.mId);
                    else
                    {
                        classes[record.mId] = record;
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
                        npcs.erase(record.mId);
                    else
                        npcs[record.mId]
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
                else if (name == "REGN")
                {
                    ESM::Region region;
                    region.load(reader, deleted);
                    if (deleted)
                        regions.erase(region.mId);
                    else
                        regions[region.mId] = std::move(region);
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
                        catalog->mPathgrids.insert_or_assign(key, std::move(grid));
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
                    while (ESM::Cell::getNextRef(reader, ref, deleted, move, moved, ESM::Cell::GetNextRefMode::LoadOnlyMoved))
                    {
                        if (!moved)
                            continue;
                        const auto target = ESM::RefId::esm3ExteriorCell(move.mTarget[0], move.mTarget[1]);
                        catalog->mMoves[ref.mRefNum] = { deleted ? ESM::RefId{} : target, ref };
                    }
                    reader.skipRecord();
                }
                else if (!readInventoryRecord(result.mInventory, reader, name, scripts))
                    reader.skipRecord();
            }
        }
        // Use the final skill records for both character progression and NPC autocalculation.
        for (const auto& [id, skill] : skills)
        {
            const auto& key = id.getRefIdString();
            result.mInventory.mSkillUse[key] = skill.mData.mUseValue[0];
            result.mInventory.mSkillUse["Specialization:" + key] = skill.mData.mSpecialization;
            result.mInventory.mGoverningAttributes[key] = skill.mData.mAttribute.getRefIdString();
        }
        for (const auto& [id, race] : races)
        {
            auto& stats = result.mInventory.mCombatStats["race:" + keyOf(id)];
            for (ESM::RefId attribute : race.mData.mAttributeValues | std::views::keys)
            {
                stats["Male" + attribute.getRefIdString()] = double(race.mData.getAttribute(attribute, true));
                stats["Female" + attribute.getRefIdString()] = double(race.mData.getAttribute(attribute, false));
            }
            for (const auto& bonus : race.mData.mBonus)
                if (!bonus.mSkill.empty())
                    stats[bonus.mSkill.getRefIdString()] = double(bonus.mBonus);
        }

        // Later plugins can override classes, skills and races independently of the NPC.
        for (const auto& [id, npc] : npcs)
        {
            const auto key = "record:" + id.serializeText();
            auto& actor = *result.mInventory.mRecords.at(key).mMorrowind;
            const auto npcClass = classes.find(ESM::RefId::stringRefId(actor.mClass));
            if (npc.mAutoCalc)
                actor.mServices = npcClass == classes.end() ? 0 : npcClass->second.mData.mServices;

            const auto race = races.find(ESM::RefId::stringRefId(actor.mRace));
            if (race == races.end())
                continue;

            const auto& data = race->second.mData;
            if (!normaliseRaceSpeed)
                result.mInventory.mCombatStats[key]["RaceWeight"]
                    = double(npc.mMale ? data.mMaleWeight : data.mFemaleWeight);
            if (!npc.mAutoCalc || npcClass == classes.end())
                continue;

            auto& stats = result.mInventory.mActors.at(key);
            for (const auto& [skillId, skill] : skills)
                stats.mSkills[skillId.getRefIdString()]
                    = ESM::calculateNpcSkill(skill, npc.mLevel, race->second, npcClass->second);

            auto& attributes = stats.mAttributes;
            for (ESM::RefId attribute : data.mAttributeValues | std::views::keys)
                attributes[attribute.getRefIdString()] = ESM::calculateNpcAttribute(
                    attribute, npc.mMale, npc.mLevel, race->second, npcClass->second, skills | std::views::values);
        }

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
            if (record.mStack && !record.mStack->mScript.empty())
                scripts.mAttachments[key.substr(7)] = Misc::StringUtils::lowerCase(record.mStack->mScript);
        }
        for (auto& [id, entry] : result.mDialogues)
            entry.setUp();

        for (const auto& [id, cell] : cells)
        {
            *cell = result.readCell(cell->mCellName);
            for (auto& object : cell->mObjects)
                result.mInventory.mPlaced.push_back(std::move(object));
            cell->mObjects.clear();
        }
        return result;
    }

    std::optional<std::string> Interior::resolveCell(std::string_view name) const
    {
        if (name.empty())
            return {};
        if (Misc::StringUtils::ciEqual(name, mCellName))
            return mCellName;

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

    static auto readReferences(const CellIndex& index, const ESM::RefId& cellId)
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

    std::optional<LuaV2::Destination> Interior::closestMarker(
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

    InteriorCell Interior::readCell(std::string_view name) const
    {
        const auto cellId = cellKey(name);
        InteriorCell region;
        region.mCellName = name;
        if (const auto grid = mIndex->mPathgrids.find(cellId); grid != mIndex->mPathgrids.end())
            region.mPathgrid = grid->second;
        const auto references = readReferences(*mIndex, cellId);
        if (const auto entry = mIndex->mCells.find(cellId); entry != mIndex->mCells.end())
        {
            region.mRegion = entry->second.mRegion;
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
            if (const auto it = mIndex->mRegions.find(region.mRegion); it != mIndex->mRegions.end())
                for (const auto& [weather, chance] : it->second.mData.mProbabilities)
                    region.mEnvironment["Chance" + std::to_string(ESM::Weather::refIdToIndex(weather))]
                        = double(chance);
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

            const auto count = region.mObjects.size();
            placeInventoryObject(mInventory, region.mObjects, ref, region.mCellName);
            // Native Project Numidium shares one exterior mesh and uses model bounds indoors.
            if (!region.mLand && region.mObjects.size() > count)
            {
                const auto& object = region.mObjects.back();
                if (object.mKind == LuaV2::Kind::NPC && object.mMorrowind)
                {
                    const bool beast = mIndex->mBeastRaces.contains(ESM::RefId::stringRefId(object.mMorrowind->mRace));
                    const VFS::Path::Normalized model(beast ? "base_animkna.nif" : "base_anim.nif");
                    region.mActorModels.push_back({ id.toUint32(), model, ref.mPos, ref.mScale });
                }
                else if (object.mKind == LuaV2::Kind::Creature && !object.mModel.empty())
                    region.mActorModels.push_back(
                        { id.toUint32(), VFS::Path::Normalized(object.mModel), ref.mPos, ref.mScale });
            }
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
                    = { *dest, { pos.pos[0], pos.pos[1], pos.pos[2] }, pos.rot[2] };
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
