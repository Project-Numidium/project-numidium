#include "recordloader.hpp"
#include "tes4index.hpp"

#include <components/esm/format.hpp>
#include <components/esm3/esmreader.hpp>
#include <components/esm3/loadacti.hpp>
#include <components/esm3/loadalch.hpp>
#include <components/esm3/loadappa.hpp>
#include <components/esm3/loadarmo.hpp>
#include <components/esm3/loadbody.hpp>
#include <components/esm3/loadbook.hpp>
#include <components/esm3/loadbsgn.hpp>
#include <components/esm3/loadcell.hpp>
#include <components/esm3/loadclas.hpp>
#include <components/esm3/loadclot.hpp>
#include <components/esm3/loadcont.hpp>
#include <components/esm3/loadcrea.hpp>
#include <components/esm3/loaddial.hpp>
#include <components/esm3/loaddoor.hpp>
#include <components/esm3/loadench.hpp>
#include <components/esm3/loadfact.hpp>
#include <components/esm3/loadglob.hpp>
#include <components/esm3/loadgmst.hpp>
#include <components/esm3/loadinfo.hpp>
#include <components/esm3/loadingr.hpp>
#include <components/esm3/loadland.hpp>
#include <components/esm3/loadlevlist.hpp>
#include <components/esm3/loadligh.hpp>
#include <components/esm3/loadlock.hpp>
#include <components/esm3/loadltex.hpp>
#include <components/esm3/loadmgef.hpp>
#include <components/esm3/loadmisc.hpp>
#include <components/esm3/loadnpc.hpp>
#include <components/esm3/loadpgrd.hpp>
#include <components/esm3/loadprob.hpp>
#include <components/esm3/loadrace.hpp>
#include <components/esm3/loadregn.hpp>
#include <components/esm3/loadrepa.hpp>
#include <components/esm3/loadscpt.hpp>
#include <components/esm3/loadskil.hpp>
#include <components/esm3/loadsndg.hpp>
#include <components/esm3/loadsoun.hpp>
#include <components/esm3/loadspel.hpp>
#include <components/esm3/loadsscr.hpp>
#include <components/esm3/loadstat.hpp>
#include <components/esm3/loadweap.hpp>
#include <components/esm3/readerscache.hpp>
#include <components/files/conversion.hpp>
#include <components/files/openfile.hpp>
#include <components/luav2/morrowindrecords.hpp>
#include <components/misc/strings/algorithm.hpp>

#include <array>
#include <fstream>

namespace EsmLoader
{
    namespace
    {
        using namespace LuaV2;
        namespace Types = MorrowindRecords;

        // Effect IDs, schools and stats are also keys in Luau gameplay tables.
        // serializeText folds case, which would make RestoreHealth a different key.
        std::string gameplayKey(const ESM::RefId& value)
        {
            return value.empty() ? std::string{} : value.getRefIdString();
        }

        std::string id(const ESM::RefId& value)
        {
            return value.empty() ? std::string{} : value.serializeText();
        }

        template <class Range, class ToString>
        void ids(RecordDefinition& out, const char* key, const Range& source, ToString toString)
        {
            auto& values = out.mArrays[key];
            for (const auto& value : source)
                values.emplace_back(toString(value));
        }

        void effects(RecordDefinition& out, const ESM::EffectList& source)
        {
            auto& rows = out.mRows["Effects"];
            for (const auto& entry : source.mList)
            {
                const auto& effect = entry.mData;
                rows.push_back({ { "EffectId", gameplayKey(effect.mEffectID) }, { "SkillId", gameplayKey(effect.mSkill) },
                    { "AttributeId", gameplayKey(effect.mAttribute) }, { "Range", double(effect.mRange) },
                    { "Area", double(effect.mArea) }, { "Duration", double(effect.mDuration) },
                    { "Min", double(effect.mMagnMin) }, { "Max", double(effect.mMagnMax) } });
            }
        }

        // ESM encodes the SELECT function as an ordinal. Expose stable names to scripts.
        constexpr std::array conditionNames{
            "FacReactionLowest", "FacReactionHighest", "RankRequirement", "Reputation", "Health_Percent",
            "PcReputation", "PcLevel", "PcHealthPercent", "PcMagicka", "PcFatigue",
            "PcStrength", "PcBlock", "PcArmorer", "PcMediumArmor", "PcHeavyArmor",
            "PcBluntWeapon", "PcLongBlade", "PcAxe", "PcSpear", "PcAthletics",
            "PcEnchant", "PcDestruction", "PcAlteration", "PcIllusion", "PcConjuration",
            "PcMysticism", "PcRestoration", "PcAlchemy", "PcUnarmored", "PcSecurity",
            "PcSneak", "PcAcrobatics", "PcLightArmor", "PcShortBlade", "PcMarksman",
            "PcMercantile", "PcSpeechcraft", "PcHandToHand", "PcGender", "PcExpelled",
            "PcCommonDisease", "PcBlightDisease", "PcClothingModifier", "PcCrimeLevel", "SameSex",
            "SameRace", "SameFaction", "FactionRankDifference", "Detected", "Alarmed",
            "Choice", "PcIntelligence", "PcWillpower", "PcAgility", "PcSpeed",
            "PcEndurance", "PcPersonality", "PcLuck", "PcCorprus", "Weather",
            "PcVampire", "Level", "Attacked", "TalkedToPc", "PcHealth",
            "CreatureTarget", "FriendHit", "Fight", "Hello", "Alarm",
            "Flee", "ShouldAttack", "Werewolf", "PcWerewolfKills", "Global",
            "Local", "Journal", "Item", "Dead", "NotId",
            "NotFaction", "NotClass", "NotRace", "NotCell", "NotLocal",
        };
        static_assert(conditionNames.size() == ESM::DialogueCondition::Function_None);

        template <class T>
        void describe(RecordDefinition& out, const T& record)
        {
            auto& fields = out.mFields;
            if constexpr (requires { record.mName; })
                out.mName = record.mName;
            if constexpr (requires { record.mModel; })
                out.mModel = record.mModel.getOriginal();
            if constexpr (requires { record.mScript; })
                fields["ScriptId"] = id(record.mScript);
            if constexpr (requires { record.mIcon; })
                fields["Icon"] = std::string(record.mIcon.getOriginal());
            if constexpr (requires { record.mDescription; })
                fields["Description"] = record.mDescription;
            if constexpr (requires { record.mTexture; })
                fields["Texture"] = std::string(record.mTexture.getOriginal());
            if constexpr (requires { record.mData.mWeight; })
                fields["Weight"] = double(record.mData.mWeight);
            if constexpr (requires { record.mData.mValue; })
                fields["Value"] = double(record.mData.mValue);
            if constexpr (requires { record.mData.mFlags; })
                fields["Flags"] = double(record.mData.mFlags);
            if constexpr (requires { record.mData.mQuality; })
                fields["Quality"] = double(record.mData.mQuality);
            if constexpr (requires { record.mData.mUses; })
                fields["Uses"] = double(record.mData.mUses);
            if constexpr (requires { record.mData.mHealth; })
                fields["Health"] = double(record.mData.mHealth);
            if constexpr (requires { record.mData.mCost; })
                fields["Cost"] = double(record.mData.mCost);
            if constexpr (requires { record.mData.mSpeed; })
                fields["Speed"] = double(record.mData.mSpeed);
            if constexpr (requires { record.mData.mSpecialization; })
                fields["Specialization"] = double(record.mData.mSpecialization);
            if constexpr (requires { record.mData.mType; } && !std::is_same_v<T, ESM::Weapon>)
                fields["Type"] = double(record.mData.mType);
            if constexpr (requires { record.mEnchant; })
            {
                fields["EnchantmentId"] = id(record.mEnchant);
                fields["EnchantCapacity"] = double(record.mData.mEnchant) / 10;
            }
            if constexpr (requires { record.mParts.mParts; })
            {
                auto& parts = out.mRows["Parts"];
                for (const auto& part : record.mParts.mParts)
                    parts.push_back({ { "Part", double(part.mPart) }, { "MaleId", id(part.mMale) },
                        { "FemaleId", id(part.mFemale) } });
            }
            if constexpr (requires { record.mEffects; })
                effects(out, record.mEffects);
            if constexpr (requires { record.mPowers; })
                ids(out, "Spells", record.mPowers.mList, id);
            if constexpr (requires { record.mSpells; })
                ids(out, "Spells", record.mSpells.mList, id);
            if constexpr (requires { record.mInventory; })
            {
                auto& contents = out.mRows["Contents"];
                for (const auto& entry : record.mInventory.mList)
                    contents.push_back({ { "RecordId", id(entry.mItem) }, { "Count", double(entry.mCount) } });
            }
            if constexpr (std::is_same_v<T, ESM::Weapon>)
            {
                const auto& data = record.mData;
                fields["Type"] = double(T::refIdToIndex(data.mType));
                fields["Reach"] = double(data.mReach);
                out.mArrays["Chop"] = { double(data.mChop[0]), double(data.mChop[1]) };
                out.mArrays["Slash"] = { double(data.mSlash[0]), double(data.mSlash[1]) };
                out.mArrays["Thrust"] = { double(data.mThrust[0]), double(data.mThrust[1]) };
            }
            else if constexpr (std::is_same_v<T, ESM::Armor>)
                fields["Armor"] = double(record.mData.mArmor);
            else if constexpr (std::is_same_v<T, ESM::Miscellaneous>)
                fields["IsKey"] = bool(record.mData.mFlags & T::Key);
            else if constexpr (std::is_same_v<T, ESM::Book>)
            {
                fields["Text"] = record.mText;
                fields["IsScroll"] = bool(record.mData.mIsScroll);
                fields["SkillId"] = id(record.mData.mSkillId);
            }
            else if constexpr (std::is_same_v<T, ESM::Light>)
            {
                fields["Time"] = double(record.mData.mTime);
                fields["Radius"] = double(record.mData.mRadius);
                fields["Color"] = double(record.mData.mColor);
                fields["SoundId"] = id(record.mSound);
                fields["IsCarryable"] = bool(record.mData.mFlags & T::Carry);
            }
            else if constexpr (std::is_same_v<T, ESM::Ingredient>)
            {
                auto& rows = out.mRows["Effects"];
                const auto& data = record.mData;
                for (unsigned i = 0; i < 4; ++i)
                    if (!data.mEffectID[i].empty())
                        rows.push_back({ { "EffectId", gameplayKey(data.mEffectID[i]) }, { "SkillId", gameplayKey(data.mSkills[i]) },
                            { "AttributeId", gameplayKey(data.mAttributes[i]) } });
            }
            else if constexpr (std::is_same_v<T, ESM::Potion>)
                fields["AutoCalculate"] = bool(record.mData.mFlags & T::Autocalc);
            else if constexpr (std::is_same_v<T, ESM::Door>)
            {
                fields["OpenSoundId"] = id(record.mOpenSound);
                fields["CloseSoundId"] = id(record.mCloseSound);
            }
            else if constexpr (std::is_same_v<T, ESM::Container>)
            {
                fields["Capacity"] = double(record.mWeight);
                fields["Flags"] = double(record.mFlags);
            }
            else if constexpr (std::is_same_v<T, ESM::NPC>)
            {
                fields["RaceId"] = id(record.mRace);
                fields["ClassId"] = id(record.mClass);
                fields["FactionId"] = id(record.mFaction);
                fields["HeadId"] = id(record.mHead);
                fields["HairId"] = id(record.mHair);
                fields["Reputation"] = double(record.mNpdt.mReputation);
                fields["IsFemale"] = bool(record.mFlags & T::Female);
                fields["Level"] = double(record.mNpdt.mLevel);
                fields["Flags"] = double(record.mFlags);
            }
            else if constexpr (std::is_same_v<T, ESM::Creature>)
            {
                fields["Level"] = double(record.mData.mLevel);
                fields["Soul"] = double(record.mData.mSoul);
                fields["Magic"] = double(record.mData.mMagic);
                fields["Scale"] = double(record.mScale);
                fields["Flags"] = double(record.mFlags);
            }
            else if constexpr (std::is_same_v<T, ESM::Enchantment>)
                fields["Charge"] = double(record.mData.mCharge);
            else if constexpr (std::is_same_v<T, ESM::MagicEffect>)
            {
                constexpr const char* units[] = { "None", "Feet", "Level", "Percentage", "Points", "TimesInt" };
                fields["MagnitudeUnit"] = std::string(units[record.getMagnitudeDisplayType()]);
                fields["NameSetting"] = std::string(ESM::MagicEffect::refIdToGmstString(record.mId));
                fields["CastingId"] = id(record.mCasting);
                fields["BoltId"] = id(record.mBolt);
                fields["BoltSoundId"] = id(record.mBoltSound);
                fields["AreaId"] = id(record.mArea);
                fields["AreaSoundId"] = id(record.mAreaSound);
                fields["Red"] = double(record.mData.mRed);
                fields["Green"] = double(record.mData.mGreen);
                fields["Blue"] = double(record.mData.mBlue);
                fields["ParticleTexture"] = std::string(record.mParticle.getOriginal());
                fields["CastSoundId"] = id(record.mCastSound);
                fields["HitId"] = id(record.mHit);
                fields["HitSoundId"] = id(record.mHitSound);
                fields["SchoolId"] = gameplayKey(record.mData.mSchool);
                fields["BaseCost"] = double(record.mData.mBaseCost);
            }
            else if constexpr (std::is_same_v<T, ESM::Sound>)
            {
                fields["File"] = record.mSound;
                fields["Volume"] = double(record.mData.mVolume);
                fields["MinRange"] = double(record.mData.mMinRange);
                fields["MaxRange"] = double(record.mData.mMaxRange);
            }
            else if constexpr (std::is_same_v<T, ESM::Race>)
            {
                const auto& data = record.mData;
                fields["IsPlayable"] = bool(data.mFlags & T::Playable);
                fields["IsBeast"] = bool(data.mFlags & T::Beast);
                fields["MaleHeight"] = double(data.mMaleHeight);
                fields["FemaleHeight"] = double(data.mFemaleHeight);
                fields["MaleWeight"] = double(data.mMaleWeight);
                fields["FemaleWeight"] = double(data.mFemaleWeight);
                auto& bonuses = out.mRows["SkillBonuses"];
                for (const auto& bonus : data.mBonus)
                    if (!bonus.mSkill.empty())
                        bonuses.push_back({ { "SkillId", id(bonus.mSkill) }, { "Bonus", double(bonus.mBonus) } });
                auto& attributes = out.mRows["Attributes"];
                for (const auto& [key, value] : data.mAttributeValues)
                    attributes.push_back({ { "AttributeId", id(key) }, { "Male", double(value.mMale) },
                        { "Female", double(value.mFemale) } });
            }
            else if constexpr (std::is_same_v<T, ESM::Class>)
            {
                fields["IsPlayable"] = record.mData.mIsPlayable;
                fields["Services"] = double(record.mData.mServices);
                ids(out, "FavoriteAttributes", record.mData.mAttribute, gameplayKey);
                ids(out, "MajorSkills", record.mData.mMajorSkills, gameplayKey);
                ids(out, "MinorSkills", record.mData.mMinorSkills, gameplayKey);
            }
            else if constexpr (std::is_same_v<T, ESM::Faction>)
            {
                ids(out, "Attributes", record.mData.mAttribute, gameplayKey);
                ids(out, "Skills", record.mData.mSkills, gameplayKey);
                auto& ranks = out.mArrays["Ranks"];
                for (const auto& rank : record.mRanks)
                    ranks.emplace_back(rank);
                auto& requirements = out.mRows["RankRequirements"];
                for (const auto& rank : record.mData.mRankData)
                    requirements.push_back({ { "Attribute1", double(rank.mAttribute1) },
                        { "Attribute2", double(rank.mAttribute2) }, { "PrimarySkill", double(rank.mPrimarySkill) },
                        { "FavouredSkill", double(rank.mFavouredSkill) }, { "Reputation", double(rank.mFactReputation) } });
                auto& reactions = out.mRows["Reactions"];
                for (const auto& [faction, reaction] : record.mReactions)
                    reactions.push_back({ { "FactionId", id(faction) }, { "Reaction", double(reaction) } });
            }
            else if constexpr (std::is_same_v<T, ESM::Skill>)
            {
                fields["AttributeId"] = id(record.mData.mAttribute);
                for (const auto value : record.mData.mUseValue)
                    out.mArrays["UseValues"].emplace_back(double(value));
            }
            else if constexpr (std::is_same_v<T, ESM::BodyPart>)
            {
                fields["RaceId"] = id(record.mRace);
                fields["Part"] = double(record.mData.mPart);
                fields["IsVampire"] = bool(record.mData.mVampire);
            }
            else if constexpr (std::is_base_of_v<ESM::LevelledListBase, T>)
            {
                fields["ChanceNone"] = double(record.mChanceNone);
                fields["Flags"] = double(record.mFlags);
                auto& rows = out.mRows["Entries"];
                for (const auto& entry : record.mList)
                    rows.push_back({ { "RecordId", id(entry.mId) }, { "Level", double(entry.mLevel) } });
            }
            else if constexpr (std::is_same_v<T, ESM::Cell>)
            {
                fields["RegionId"] = id(record.mRegion);
                fields["IsQuasiExterior"] = bool(record.mData.mFlags & T::QuasiEx);
                fields["IsInterior"] = !record.isExterior();
                fields["GridX"] = double(record.mData.mX);
                fields["GridY"] = double(record.mData.mY);
            }
            else if constexpr (std::is_same_v<T, ESM::Region>)
            {
                fields["SleepListId"] = id(record.mSleepList);
                fields["MapColor"] = double(record.mMapColor);
                auto& chances = out.mRows["WeatherChances"];
                for (const auto& [weather, chance] : record.mData.mProbabilities)
                    chances.push_back({ { "WeatherId", id(weather) }, { "Chance", double(chance) } });
            }
            else if constexpr (std::is_same_v<T, ESM::Global> || std::is_same_v<T, ESM::GameSetting>)
            {
                const auto& value = record.mValue;
                if (value.getType() == ESM::VT_String)
                    fields["Value"] = value.getString();
                else if (value.getType() == ESM::VT_Float)
                    fields["Value"] = double(value.getFloat());
                else if (value.getType() != ESM::VT_None)
                    fields["Value"] = double(value.getInteger());
            }
            else if constexpr (std::is_same_v<T, ESM::Script>)
            {
                auto& locals = out.mArrays["Locals"];
                for (const auto& name : record.mVarNames)
                    locals.emplace_back(name);
            }
            else if constexpr (std::is_same_v<T, ESM::SoundGenerator>)
            {
                fields["SoundId"] = id(record.mSound);
                fields["CreatureId"] = id(record.mCreature);
                fields["Type"] = double(record.mType);
            }
            else if constexpr (std::is_same_v<T, ESM::LandTexture>)
                fields["Index"] = double(record.mIndex);
            else if constexpr (std::is_same_v<T, ESM::Land>)
            {
                fields["GridX"] = double(record.mX);
                fields["GridY"] = double(record.mY);
            }
            else if constexpr (std::is_same_v<T, ESM::Pathgrid>)
            {
                auto& points = out.mRows["Points"];
                auto& edges = out.mRows["Edges"];
                for (const auto& point : record.mPoints)
                    points.push_back(
                        { { "X", double(point.mX) }, { "Y", double(point.mY) }, { "Z", double(point.mZ) } });
                for (const auto& edge : record.mEdges)
                    edges.push_back({ { "From", double(edge.mV0 + 1) }, { "To", double(edge.mV1 + 1) } });
            }
            else if constexpr (std::is_same_v<T, ESM::Dialogue>)
                fields["Type"] = double(record.mType);
            else if constexpr (std::is_same_v<T, ESM::DialInfo>)
            {
                fields["PreviousId"] = id(record.mPrev);
                fields["NextId"] = id(record.mNext);
                fields["RaceId"] = id(record.mRace);
                fields["ClassId"] = id(record.mClass);
                fields["FactionId"] = id(record.mFaction);
                fields["FactionLess"] = record.mFactionLess;
                fields["PlayerFactionId"] = id(record.mPcFaction);
                fields["Cell"] = id(record.mCell);
                fields["JournalIndex"] = double(record.mData.mJournalIndex);
                fields["QuestStatus"] = double(record.mQuestStatus);
                fields["Disposition"] = double(record.mData.mDisposition);
                fields["Rank"] = double(record.mData.mRank);
                fields["Gender"] = double(record.mData.mGender);
                fields["PlayerRank"] = double(record.mData.mPCrank);
                fields["ResultScript"] = record.mResultScript;
                auto& conditions = out.mRows["Conditions"];
                for (const auto& select : record.mSelects)
                {
                    const auto index = static_cast<std::size_t>(select.mFunction);
                    const auto name = index < conditionNames.size() ? conditionNames[index] : "Unknown";
                    conditions.push_back({ { "Function", std::string(name) }, { "Variable", select.mVariable },
                        { "Comparison", double(select.mComparison - '0') },
                        { "Value", std::visit([](auto value) { return double(value); }, select.mValue) } });
                }
                fields["Response"] = record.mResponse;
                fields["Sound"] = record.mSound;
                fields["ActorId"] = id(record.mActor);
            }
        }

        template <class T>
        void read(RecordCatalog& catalog, ESM::ESMReader& reader, const RecordType& type, std::string& topic)
        {
            T record{};
            bool deleted = false;
            record.load(reader, deleted);
            std::string key;
            if constexpr (std::is_same_v<T, ESM::Land>)
                key = id(ESM::RefId::esm3ExteriorCell(record.mX, record.mY));
            else if constexpr (std::is_same_v<T, ESM::Pathgrid>)
            {
                const auto& data = record.mData;
                key = data.mX == 0 && data.mY == 0 && catalog.find(id(record.mCell), "Cells")
                    ? id(record.mCell)
                    : id(ESM::RefId::esm3ExteriorCell(data.mX, data.mY));
            }
            else if constexpr (std::is_same_v<T, ESM::MagicEffect> || std::is_same_v<T, ESM::Skill>)
                key = gameplayKey(record.mId);
            else
                key = id(record.mId);
            if constexpr (std::is_same_v<T, ESM::Dialogue>)
                topic = key;
            if (key.empty())
                return;
            if (deleted)
                return catalog.erase(type, key);
            RecordDefinition out{ &type, std::move(key) };
            describe(out, record);
            if constexpr (std::is_same_v<T, ESM::DialInfo>)
                out.mFields["TopicId"] = topic;
            catalog.insert(std::move(out));
        }

        void readFile(RecordCatalog& catalog, ESM::ESMReader& reader, std::size_t index,
            const std::function<void(std::size_t, float)>& progress)
        {
            std::string topic;
            std::size_t records = 0;
            while (reader.hasMoreRecs())
            {
                if (progress && records++ % 512 == 0)
                    progress(index, static_cast<float>(reader.getFileOffset()) / reader.getFileSize());
                const auto name = reader.getRecName();
                reader.getRecHeader();
                if (name == "APPA")
                    read<ESM::Apparatus>(catalog, reader, Types::Apparatus, topic);
                else if (name == "ARMO")
                    read<ESM::Armor>(catalog, reader, Types::Armor, topic);
                else if (name == "BOOK")
                    read<ESM::Book>(catalog, reader, Types::Book, topic);
                else if (name == "CLOT")
                    read<ESM::Clothing>(catalog, reader, Types::Clothing, topic);
                else if (name == "INGR")
                    read<ESM::Ingredient>(catalog, reader, Types::Ingredient, topic);
                else if (name == "LIGH")
                    read<ESM::Light>(catalog, reader, Types::Light, topic);
                else if (name == "LOCK")
                    read<ESM::Lockpick>(catalog, reader, Types::Lockpick, topic);
                else if (name == "MISC")
                    read<ESM::Miscellaneous>(catalog, reader, Types::Miscellaneous, topic);
                else if (name == "ALCH")
                    read<ESM::Potion>(catalog, reader, Types::Potion, topic);
                else if (name == "PROB")
                    read<ESM::Probe>(catalog, reader, Types::Probe, topic);
                else if (name == "REPA")
                    read<ESM::Repair>(catalog, reader, Types::Repair, topic);
                else if (name == "WEAP")
                    read<ESM::Weapon>(catalog, reader, Types::Weapon, topic);
                else if (name == "NPC_")
                    read<ESM::NPC>(catalog, reader, Types::NPC, topic);
                else if (name == "CREA")
                    read<ESM::Creature>(catalog, reader, Types::Creature, topic);
                else if (name == "ACTI")
                    read<ESM::Activator>(catalog, reader, Types::Activator, topic);
                else if (name == "CONT")
                    read<ESM::Container>(catalog, reader, Types::Container, topic);
                else if (name == "DOOR")
                    read<ESM::Door>(catalog, reader, Types::Door, topic);
                else if (name == "STAT")
                    read<ESM::Static>(catalog, reader, Types::Static, topic);
                else if (name == "SPEL")
                    read<ESM::Spell>(catalog, reader, Types::Spell, topic);
                else if (name == "ENCH")
                    read<ESM::Enchantment>(catalog, reader, Types::Enchantment, topic);
                else if (name == "MGEF")
                    read<ESM::MagicEffect>(catalog, reader, Types::MagicEffect, topic);
                else if (name == "SOUN")
                    read<ESM::Sound>(catalog, reader, Types::Sound, topic);
                else if (name == "RACE")
                    read<ESM::Race>(catalog, reader, Types::Race, topic);
                else if (name == "CLAS")
                    read<ESM::Class>(catalog, reader, Types::Class, topic);
                else if (name == "BSGN")
                    read<ESM::BirthSign>(catalog, reader, Types::BirthSign, topic);
                else if (name == "FACT")
                    read<ESM::Faction>(catalog, reader, Types::Faction, topic);
                else if (name == "SKIL")
                    read<ESM::Skill>(catalog, reader, Types::Skill, topic);
                else if (name == "BODY")
                    read<ESM::BodyPart>(catalog, reader, Types::BodyPart, topic);
                else if (name == "LEVI")
                    read<ESM::ItemLevList>(catalog, reader, Types::LeveledItem, topic);
                else if (name == "LEVC")
                    read<ESM::CreatureLevList>(catalog, reader, Types::LeveledCreature, topic);
                else if (name == "CELL")
                    read<ESM::Cell>(catalog, reader, Types::Cell, topic);
                else if (name == "REGN")
                    read<ESM::Region>(catalog, reader, Types::Region, topic);
                else if (name == "GLOB")
                    read<ESM::Global>(catalog, reader, Types::Global, topic);
                else if (name == "GMST")
                    read<ESM::GameSetting>(catalog, reader, Types::GameSetting, topic);
                else if (name == "SCPT")
                    read<ESM::Script>(catalog, reader, Types::Script, topic);
                else if (name == "SSCR")
                    read<ESM::StartScript>(catalog, reader, Types::StartScript, topic);
                else if (name == "SNDG")
                    read<ESM::SoundGenerator>(catalog, reader, Types::SoundGenerator, topic);
                else if (name == "LTEX")
                    read<ESM::LandTexture>(catalog, reader, Types::LandTexture, topic);
                else if (name == "LAND")
                    read<ESM::Land>(catalog, reader, Types::Land, topic);
                else if (name == "PGRD")
                    read<ESM::Pathgrid>(catalog, reader, Types::Pathgrid, topic);
                else if (name == "DIAL")
                    read<ESM::Dialogue>(catalog, reader, Types::Dialogue, topic);
                else if (name == "INFO")
                    read<ESM::DialInfo>(catalog, reader, Types::DialogueInfo, topic);
                else
                    reader.skipRecord();
            }
        }
    }

    LuaV2::RecordDefinition describeInfo(const ESM::DialInfo& info)
    {
        RecordDefinition out{ &Types::DialogueInfo, id(info.mId) };
        describe(out, info);
        return out;
    }

    template <class T>
    void addInventoryRecord(LuaV2::RecordCatalog& catalog, const T& record, const LuaV2::RecordType& type)
    {
        const auto key = std::is_same_v<T, ESM::MagicEffect> ? gameplayKey(record.mId) : id(record.mId);
        LuaV2::RecordDefinition out{ &type, key };
        describe(out, record);
        catalog.insert(std::move(out));
    }

    template void addInventoryRecord(RecordCatalog&, const ESM::Apparatus&, const RecordType&);
    template void addInventoryRecord(RecordCatalog&, const ESM::Armor&, const RecordType&);
    template void addInventoryRecord(RecordCatalog&, const ESM::Book&, const RecordType&);
    template void addInventoryRecord(RecordCatalog&, const ESM::Clothing&, const RecordType&);
    template void addInventoryRecord(RecordCatalog&, const ESM::Ingredient&, const RecordType&);
    template void addInventoryRecord(RecordCatalog&, const ESM::Light&, const RecordType&);
    template void addInventoryRecord(RecordCatalog&, const ESM::Lockpick&, const RecordType&);
    template void addInventoryRecord(RecordCatalog&, const ESM::Miscellaneous&, const RecordType&);
    template void addInventoryRecord(RecordCatalog&, const ESM::Potion&, const RecordType&);
    template void addInventoryRecord(RecordCatalog&, const ESM::Probe&, const RecordType&);
    template void addInventoryRecord(RecordCatalog&, const ESM::Repair&, const RecordType&);
    template void addInventoryRecord(RecordCatalog&, const ESM::Weapon&, const RecordType&);
    template void addInventoryRecord(RecordCatalog&, const ESM::Creature&, const RecordType&);
    template void addInventoryRecord(RecordCatalog&, const ESM::Enchantment&, const RecordType&);
    template void addInventoryRecord(RecordCatalog&, const ESM::MagicEffect&, const RecordType&);
    template void addInventoryRecord(RecordCatalog&, const ESM::Spell&, const RecordType&);
    template void addInventoryRecord(RecordCatalog&, const ESM::GameSetting&, const RecordType&);

    std::shared_ptr<const LuaV2::RecordCatalog> loadRecords(std::span<const std::filesystem::path> files,
        const std::function<void(std::size_t, float)>& progress)
    {
        if (const auto index = loadTes4Index(files, progress, false))
            return index->mRecords;
        auto catalog = std::make_shared<LuaV2::RecordCatalog>();
        ToUTF8::Utf8Encoder encoder(ToUTF8::WINDOWS_1252);
        ESM::ReadersCache readers;
        for (std::size_t index = 0; index < files.size(); ++index)
        {
            const auto& path = files[index];
            if (Misc::StringUtils::ciEqual(Files::pathToUnicodeString(path.extension()), ".nscripts"))
                continue;
            auto stream = Files::openBinaryInputFileStream(path);
            if (ESM::readFormat(*stream) != ESM::Format::Tes3)
                throw std::runtime_error("Expected TES3 content in " + Files::pathToUnicodeString(path));
            stream->seekg(0);
            auto item = readers.get(index);
            auto& reader = *item;
            reader.setEncoder(&encoder);
            reader.open(std::move(stream), path);
            reader.setIndex(static_cast<int>(index));
            reader.resolveParentFileIndices(readers);
            readFile(*catalog, reader, index, progress);
        }
        return catalog;
    }
}
