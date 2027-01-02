#include <array>
#include <bit>
#include <cstring>
#include "tes4index.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <unordered_set>

#include <components/esm/format.hpp>
#include <components/esm4/loadacti.hpp>
#include <components/esm4/loadalch.hpp>
#include <components/esm4/loadammo.hpp>
#include <components/esm4/loadappa.hpp>
#include <components/esm4/loadbook.hpp>
#include <components/esm4/loadsgst.hpp>
#include <components/esm4/loadslgm.hpp>
#include <components/esm4/loadlvli.hpp>
#include <components/esm4/loadarmo.hpp>
#include <components/esm4/loadcell.hpp>
#include <components/esm4/loadclot.hpp>
#include <components/esm4/loadcont.hpp>
#include <components/esm4/loadcrea.hpp>
#include <components/esm4/loaddoor.hpp>
#include <components/esm4/loadeyes.hpp>
#include <components/esm4/loadfurn.hpp>
#include <components/esm4/loadgmst.hpp>
#include <components/esm4/loadhair.hpp>
#include <components/esm4/loadingr.hpp>
#include <components/esm4/loadkeym.hpp>
#include <components/esm4/loadligh.hpp>
#include <components/esm4/loadmisc.hpp>
#include <components/esm4/loadnpc.hpp>
#include <components/esm4/loadrace.hpp>
#include <components/esm4/loadregn.hpp>
#include <components/esm4/loadsoun.hpp>
#include <components/esm4/loadstat.hpp>
#include <components/esm4/loadweap.hpp>
#include <components/esm4/readerutils.hpp>
#include <components/esm4/script.hpp>
#include <components/obscript/functions.hpp>
#include <components/esm4/soundparams.hpp>
#include <components/files/conversion.hpp>
#include <components/files/openfile.hpp>
#include <components/luav2/sessionrules.hpp>
#include <components/misc/strings/algorithm.hpp>
#include <components/misc/strings/lower.hpp>
#include <components/toutf8/toutf8.hpp>

namespace EsmLoader
{
    namespace
    {
        using namespace ESM4;

        struct SkillField
        {
            const char* mName;
            Race::SkillIndex mIndex;
            std::uint8_t Npc::SkillValues::*mValue;
        };

        constexpr SkillField skills[] = {
            { "Armorer", Race::Skill_Armorer, &Npc::SkillValues::mArmorer },
            { "Athletics", Race::Skill_Athletics, &Npc::SkillValues::mAthletics },
            { "Blade", Race::Skill_Blade, &Npc::SkillValues::mBlade },
            { "Block", Race::Skill_Block, &Npc::SkillValues::mBlock },
            { "Blunt", Race::Skill_Blunt, &Npc::SkillValues::mBlunt },
            { "HandToHand", Race::Skill_HandToHand, &Npc::SkillValues::mHandToHand },
            { "HeavyArmor", Race::Skill_HeavyArmor, &Npc::SkillValues::mHeavyArmor },
            { "Alchemy", Race::Skill_Alchemy, &Npc::SkillValues::mAlchemy },
            { "Alteration", Race::Skill_Alteration, &Npc::SkillValues::mAlteration },
            { "Conjuration", Race::Skill_Conjuration, &Npc::SkillValues::mConjuration },
            { "Destruction", Race::Skill_Destruction, &Npc::SkillValues::mDestruction },
            { "Illusion", Race::Skill_Illusion, &Npc::SkillValues::mIllusion },
            { "Mysticism", Race::Skill_Mysticism, &Npc::SkillValues::mMysticism },
            { "Restoration", Race::Skill_Restoration, &Npc::SkillValues::mRestoration },
            { "Acrobatics", Race::Skill_Acrobatics, &Npc::SkillValues::mAcrobatics },
            { "LightArmor", Race::Skill_LightArmor, &Npc::SkillValues::mLightArmor },
            { "Marksman", Race::Skill_Marksman, &Npc::SkillValues::mMarksman },
            { "Mercantile", Race::Skill_Mercantile, &Npc::SkillValues::mMercantile },
            { "Security", Race::Skill_Security, &Npc::SkillValues::mSecurity },
            { "Sneak", Race::Skill_Sneak, &Npc::SkillValues::mSneak },
            { "Speechcraft", Race::Skill_Speechcraft, &Npc::SkillValues::mSpeechcraft },
        };

        void readSkill(Reader& reader, const Tes4Index& index, LuaV2::RecordCatalog& records)
        {
            static constexpr LuaV2::RecordType type{ "SKIL", "TES4SkillRecord", &LuaV2::recordBase };
            const auto id = index.key(reader.getFormIdFromHeader());
            if (reader.hdr().record.flags & Rec_Deleted)
            {
                records.erase(type, id);
                reader.skipRecordData();
                return;
            }
            reader.getRecordData();
            LuaV2::RecordDefinition record{ &type, id };
            const auto text = [&](const char* field) {
                std::string value;
                reader.getZString(value);
                record.mFields[field] = std::move(value);
            };
            while (reader.getSubRecordHeader())
            {
                const auto& sub = reader.subRecordHeader();
                switch (sub.typeId)
                {
                    case ESM::fourCC("EDID"):
                        text("EditorId");
                        break;
                    case ESM::fourCC("ICON"):
                        text("Icon");
                        break;
                    case ESM::fourCC("DESC"):
                        text("Description");
                        break;
                    case ESM::fourCC("ANAM"):
                        text("ApprenticeMessage");
                        break;
                    case ESM::fourCC("JNAM"):
                        text("JourneymanMessage");
                        break;
                    case ESM::fourCC("ENAM"):
                        text("ExpertMessage");
                        break;
                    case ESM::fourCC("MNAM"):
                        text("MasterMessage");
                        break;
                    case ESM::fourCC("INDX"):
                    {
                        if (sub.dataSize != 4)
                            throw std::runtime_error("Invalid SKIL index in " + id);
                        std::uint32_t skill;
                        reader.get(skill);
                        record.mFields["SkillIndex"] = double(skill);
                        for (const auto& field : skills)
                            if (static_cast<std::uint32_t>(field.mIndex) == skill)
                                record.mFields["SkillName"] = std::string(field.mName);
                        break;
                    }
                    case ESM::fourCC("DATA"):
                    {
                        if (sub.dataSize != 20)
                            throw std::runtime_error("Invalid SKIL data in " + id);
                        std::uint32_t actorValue, attribute, specialization;
                        float first, second;
                        reader.get(actorValue);
                        reader.get(attribute);
                        reader.get(specialization);
                        reader.get(first);
                        reader.get(second);
                        record.mFields["ActorValue"] = double(actorValue);
                        record.mFields["GoverningAttribute"] = double(attribute);
                        record.mFields["Specialization"] = double(specialization);
                        record.mFields["UseValue1"] = double(first);
                        record.mFields["UseValue2"] = double(second);
                        break;
                    }
                    default:
                        reader.skipSubRecordData();
                }
            }
            records.insert(std::move(record));
        }

        template <class T>
        void readBase(Reader& reader, const Tes4Index& index, LuaV2::RecordCatalog& records,
            const LuaV2::RecordType& parent = LuaV2::worldObjectRecord)
        {
            static const std::string collection = ESM::printName(reader.hdr().record.typeId);
            static const LuaV2::RecordType type{ collection,
                [](std::string_view fallback) -> std::string_view {
                    if constexpr (std::is_same_v<T, Npc>)
                        return "TES4NPCRecord";
                    if constexpr (std::is_same_v<T, Creature>)
                        return "TES4CreatureRecord";
                    if constexpr (std::is_same_v<T, Race>)
                        return "TES4RaceRecord";
                    if constexpr (std::is_same_v<T, Hair>)
                        return "TES4HairRecord";
                    if constexpr (std::is_same_v<T, Eyes>)
                        return "TES4EyesRecord";
                    if constexpr (std::is_same_v<T, Armor> || std::is_same_v<T, Clothing>)
                        return "TES4WearableRecord";
                    if constexpr (std::is_same_v<T, Weapon>)
                        return "TES4WeaponRecord";
                    if constexpr (std::is_same_v<T, Sound>)
                        return "TES4SoundRecord";
                    return fallback;
                }(parent.mClass),
                &parent };
            const auto id = index.key(reader.getFormIdFromHeader());
            if (reader.hdr().record.flags & Rec_Deleted)
            {
                records.erase(type, id);
                reader.skipRecordData();
                return;
            }
            reader.getRecordData();
            T value{};
            value.load(reader);
            LuaV2::RecordDefinition record{ &type, id };
            record.mFields["EditorId"] = value.mEditorId;
            if constexpr (requires { value.mFullName; })
                record.mName = value.mFullName;
            if constexpr (requires { value.mModel; })
                record.mModel = value.mModel.getOriginal();
            if (&parent == &LuaV2::itemRecord)
            {
                record.mFields["QuestItem"] = bool(reader.hdr().record.flags & Rec_Persistent);
                record.mFields["ItemType"] = collection;
                if constexpr (requires { std::string(value.mIcon); })
                    record.mFields["Icon"] = std::string(value.mIcon);
            }
            if constexpr (std::is_same_v<T, Ammunition>)
            {
                record.mFields["Weight"] = double(value.mData.mWeight);
                record.mFields["Value"] = double(value.mData.mValue);
                if (value.mScript.mIndex)
                    record.mFields["ScriptId"] = index.key(value.mScript);
            }
            if constexpr (std::is_same_v<T, Potion>)
            {
                record.mFields["Weight"] = double(value.mData.weight);
                record.mFields["Value"] = double(value.mItem.value);
            }
            if constexpr (std::is_same_v<T, LevelledItem>)
            {
                record.mFields["ChanceNone"] = double(std::clamp<int>(value.chanceNone(), 0, 100));
                record.mFields["Each"] = value.calcEachItemInCount();
                record.mFields["AllLevels"] = value.calcAllLvlLessThanPlayer();
                auto& contents = record.mRows["Contents"];
                for (const auto& entry : value.mLvlObject)
                {
                    const auto form = ESM::FormId::fromUint32(entry.item);
                    if (form.mIndex && size_t(form.mContentFile) < index.mNames.size())
                        contents.push_back({ { "RecordId", index.key(form) }, { "Count", double(std::max<int>(1, entry.count)) },
                            { "Level", double(std::max<int>(1, entry.level)) } });
                }
            }
            if constexpr (std::is_same_v<T, Weapon>)
            {
                record.mFields["Icon"] = value.mIcon;
                record.mFields["WeaponType"] = double(value.mData.type);
                record.mFields["BaseDamage"] = double(value.mData.damage);
                record.mFields["AttackSpeed"] = double(value.mData.speed);
                record.mFields["Reach"] = double(value.mData.reach);
            }
            if constexpr (std::is_same_v<T, Armor> || std::is_same_v<T, Clothing>)
            {
                record.mModel = value.mModelMaleWorld.empty() ? value.mModelFemaleWorld.getOriginal()
                                                              : value.mModelMaleWorld.getOriginal();
                record.mFields["MaleModel"] = value.mModelMale.getOriginal();
                record.mFields["FemaleModel"] = value.mModelFemale.getOriginal();
                record.mFields["MaleWorldModel"] = value.mModelMaleWorld.getOriginal();
                record.mFields["FemaleWorldModel"] = value.mModelFemaleWorld.getOriginal();
                record.mFields["Armor"] = std::is_same_v<T, Armor>;
                if constexpr (std::is_same_v<T, Armor>)
                    record.mFields["Slots"] = double(value.mArmorFlags & 0xffff);
                else
                    record.mFields["Slots"] = double(value.mClothingFlags & 0xffff);
            }
            if constexpr (std::is_same_v<T, Creature>)
            {
                record.mFields["BaseScale"] = std::isfinite(value.mBaseScale) && value.mBaseScale > 0
                    ? double(value.mBaseScale) : 1.;
                for (const auto& part : value.mNif)
                    record.mArrays["Parts"].emplace_back(part);
                record.mArrays.try_emplace("Parts");
            }
            if constexpr (std::is_same_v<T, Armor>)
            {
                record.mFields["HeavyArmor"] = bool(value.mGeneralFlags & Armor::TES4_HeavyArmor);
                record.mFields["Weight"] = double(value.mData.mWeight);
                record.mFields["Value"] = double(value.mData.mValue);
            }
            else if constexpr (requires { value.mData.weight; value.mData.value; })
            {
                record.mFields["Weight"] = double(value.mData.weight);
                record.mFields["Value"] = double(value.mData.value);
            }
            if constexpr (requires { value.mAIPackages; })
                for (const auto package : value.mAIPackages)
                    if (package.mIndex && size_t(package.mContentFile) < index.mNames.size())
                        record.mArrays["PackageIds"].emplace_back(index.key(package));
            if constexpr (requires { value.mScriptId; })
                if (value.mScriptId.mIndex)
                    record.mFields["ScriptId"] = index.key(value.mScriptId);
            if constexpr (std::is_same_v<T, Light>)
            {
                record.mFields["Color"] = double(value.mData.colour);
                record.mFields["Radius"] = double(value.mData.radius);
                record.mFields["Flags"] = double(value.mData.flags);
                record.mFields["Fade"] = double(value.mFade);
                record.mFields["Falloff"] = double(value.mData.falloff);
                record.mFields["FieldOfView"] = double(value.mData.FOV);
            }
            if constexpr (std::is_same_v<T, Npc> || std::is_same_v<T, Creature>)
            {
                if constexpr (std::is_same_v<T, Creature>)
                {
                    record.mFields["Speed"] = double(value.mData.attribs.speed);
                    record.mFields["Strength"] = double(value.mData.attribs.strength);
                }
                record.mFields["Essential"] = bool(value.mBaseConfig.tes4.flags & Npc::TES4_Essential);
                if constexpr (std::is_same_v<T, Npc>)
                    record.mFields["BaseHealth"] = double(value.mData.mHealth);
                else
                    record.mFields["BaseHealth"] = double(value.mData.health);
            }
            if constexpr (requires { value.mInventory; })
            {
                auto& contents = record.mRows["Contents"];
                for (const auto& item : value.mInventory)
                {
                    const auto form = ESM::FormId::fromUint32(item.item);
                    if (form.mIndex && size_t(form.mContentFile) < index.mNames.size())
                        contents.push_back({ { "RecordId", index.key(form) },
                            { "Count", double(static_cast<int32_t>(item.count)) } });
                }
            }
            if constexpr (std::is_same_v<T, Npc> || std::is_same_v<T, Creature>)
            {
                auto& spells = record.mArrays["SpellIds"];
                for (auto spell : value.mSpell)
                    if (spell.mIndex && size_t(spell.mContentFile) < index.mNames.size())
                        spells.emplace_back(index.key(spell));
                for (const auto& membership : value.mFactions)
                {
                    const auto form = ESM::FormId::fromUint32(membership.faction);
                    if (form.mIndex && size_t(form.mContentFile) < index.mNames.size())
                        record.mRows["Factions"].push_back({ { "Id", index.key(form) }, { "Rank", double(membership.rank) } });
                }
            }
            if constexpr (std::is_same_v<T, Npc> || std::is_same_v<T, Race>)
            {
                const auto reference = [&](ESM::FormId form) {
                    return form.mIndex && size_t(form.mContentFile) < index.mNames.size() ? index.key(form)
                                                                                          : std::string{};
                };
                const auto weights = [&](const char* field, const auto& values) {
                    auto& out = record.mArrays[field];
                    for (float f : values)
                        out.emplace_back(std::isfinite(f) ? double(f) : 0.);
                };
                weights("SymmetricShapeWeights", value.mSymShapeModeCoefficients);
                weights("AsymmetricShapeWeights", value.mAsymShapeModeCoefficients);
                weights("TextureWeights", value.mSymTextureModeCoefficients);
                if constexpr (std::is_same_v<T, Npc>)
                {
                    record.mFields["RaceId"] = reference(value.mRace);
                    record.mFields["ClassId"] = reference(value.mClass);
                    record.mFields["Level"] = double(value.mBaseConfig.tes4.levelOrOffset);
                    record.mFields["LevelOffset"] = bool(value.mBaseConfig.tes4.flags & Npc::TES4_PCLevelOffset);
                    record.mFields["MinLevel"] = double(value.mBaseConfig.tes4.calcMin);
                    record.mFields["MaxLevel"] = double(value.mBaseConfig.tes4.calcMax);
                    record.mFields["HairId"] = reference(value.mHair);
                    record.mFields["EyesId"] = reference(value.mEyes);
                    record.mFields["IsFemale"] = bool(value.mBaseConfig.tes4.flags & Npc::TES4_Female);
                    record.mFields["Speed"] = double(value.mData.mAttribs.speed);
                    record.mFields["Strength"] = double(value.mData.mAttribs.strength);
                    for (const auto& skill : skills)
                        record.mFields[skill.mName] = double(value.mData.mSkills.*skill.mValue);
                    record.mFields["Flags"] = double(value.mBaseConfig.tes4.flags);
                    record.mFields["HairLength"] = std::isfinite(value.mHairLength) ? double(value.mHairLength) : 0.;
                    const auto& rgb = value.mHairColour;
                    record.mFields["HairColor"] = double((rgb.mRed << 16) | (rgb.mGreen << 8) | rgb.mBlue);
                }
                else
                {
                    const auto scale = [](float f) { return std::isfinite(f) && f > 0 ? double(f) : 1.; };
                    record.mFields["Description"] = value.mDesc;
                    record.mFields["RaceFlags"] = double(value.mRaceFlags);
                    record.mFields["MaleVoiceRaceId"] = reference(value.mVNAM[0]);
                    record.mFields["FemaleVoiceRaceId"] = reference(value.mVNAM[1]);
                    for (const auto& skill : skills)
                    {
                        const auto bonus = value.mSkillBonus.find(skill.mIndex);
                        record.mFields[std::string(skill.mName) + "Bonus"]
                            = bonus == value.mSkillBonus.end() ? 0. : double(bonus->second);
                    }
                    const auto attributes = [&](const char* key, const AttributeValues& values) {
                        record.mArrays[key] = { double(values.strength), double(values.intelligence),
                            double(values.willpower), double(values.agility), double(values.speed),
                            double(values.endurance), double(values.personality), double(values.luck) };
                    };
                    attributes("MaleAttributes", value.mAttribMale);
                    attributes("FemaleAttributes", value.mAttribFemale);
                    record.mFields["MaleHeight"] = scale(value.mHeightMale);
                    record.mFields["MaleWeight"] = scale(value.mWeightMale);
                    record.mFields["FemaleHeight"] = scale(value.mHeightFemale);
                    record.mFields["FemaleWeight"] = scale(value.mWeightFemale);
                    record.mFields["MaleHairId"] = reference(value.mDefaultHair[0]);
                    record.mFields["FemaleHairId"] = reference(value.mDefaultHair[1]);
                    auto& hair = record.mArrays["HairChoices"];
                    for (auto form : value.mHairChoices)
                        hair.emplace_back(reference(form));
                    auto& eyes = record.mArrays["EyeChoices"];
                    for (auto form : value.mEyeChoices)
                        eyes.emplace_back(reference(form));
                    const auto parts = [&](const char* field, const auto& values) {
                        auto& out = record.mRows[field];
                        for (const auto& part : values)
                            out.push_back({ { "Model", part.mMesh }, { "Texture", part.mTexture } });
                    };
                    parts("HeadParts", value.mHeadParts);
                    parts("FemaleHeadParts", value.mHeadPartsFemale);
                    parts("MaleBodyParts", value.mBodyPartsMale);
                    parts("FemaleBodyParts", value.mBodyPartsFemale);
                    weights("FemaleSymmetricShapeWeights", value.mSymShapeModeCoeffFemale);
                    weights("FemaleAsymmetricShapeWeights", value.mAsymShapeModeCoeffFemale);
                    weights("FemaleTextureWeights", value.mSymTextureModeCoeffFemale);
                }
            }
            if constexpr (std::is_same_v<T, Hair> || std::is_same_v<T, Eyes>)
            {
                record.mFields["Texture"] = value.mIcon;
                record.mFields["Flags"] = double(value.mData.flags);
            }
            if constexpr (std::is_same_v<T, Sound>)
            {
                const auto params = soundParams(value.mData);
                record.mFields["File"] = value.mSoundFile;
                record.mFields["Volume"] = double(params.mVolume);
                record.mFields["MinDistance"] = double(params.mNear);
                record.mFields["MaxDistance"] = double(params.mFar);
                record.mFields["Loop"] = bool(value.mData.flags & Sound::Flag_Loop);
                record.mFields["Spatial"] = !(value.mData.flags & Sound::Flag_2D);
                record.mFields["IgnoreEnvironment"] = bool(value.mData.flags & Sound::Flag_EnvIgnored);
            }
            if constexpr (std::is_same_v<T, Activator>)
            {
                if (value.mLoopingSound.mIndex)
                    record.mFields["SoundId"] = index.key(value.mLoopingSound);
            }
            if constexpr (std::is_same_v<T, Light>)
            {
                if (value.mSound.mIndex)
                    record.mFields["SoundId"] = index.key(value.mSound);
            }
            if constexpr (std::is_same_v<T, Door>)
            {
                if (value.mOpenSound.mIndex)
                    record.mFields["OpenSoundId"] = index.key(value.mOpenSound);
                if (value.mCloseSound.mIndex)
                    record.mFields["CloseSoundId"] = index.key(value.mCloseSound);
            }
            records.insert(std::move(record));
        }

        // TES4 spells reference effects by four-character code, independent of plugin load order.
        struct MagicIndex
        {
            struct Spell
            {
                std::string mEditorId, mName;
                std::vector<std::string> mEffects;
                std::uint32_t mType = 0;
            };
            struct Effect
            {
                std::string mCode, mIcon, mItem;
                std::uint32_t mFlags = 0;
            };
            std::map<std::string, Spell> mSpells;
            std::map<std::string, Effect> mEffects;

            void read(Reader& reader, const Tes4Index& index)
            {
                const auto id = index.key(reader.getFormIdFromHeader());
                const bool effect = reader.hdr().record.typeId == REC_MGEF;
                if (reader.hdr().record.flags & Rec_Deleted)
                {
                    if (effect)
                        mEffects.erase(id);
                    else
                        mSpells.erase(id);
                    reader.skipRecordData();
                    return;
                }
                reader.getRecordData();
                Spell spell;
                Effect definition;
                while (reader.getSubRecordHeader())
                {
                    const auto& sub = reader.subRecordHeader();
                    if (sub.typeId == ESM::fourCC("EDID"))
                        reader.getZString(spell.mEditorId);
                    else if (effect && sub.typeId == ESM::fourCC("ICON"))
                        reader.getZString(definition.mIcon);
                    else if (effect && sub.typeId == ESM::fourCC("DATA") && sub.dataSize >= 12)
                    {
                        reader.get(definition.mFlags);
                        reader.skipSubRecordData(4);
                        ESM::FormId form;
                        reader.getFormId(form);
                        if (definition.mFlags & 0x30000) // UsesWeapon or UsesArmor
                            definition.mItem = index.key(form);
                        reader.skipSubRecordData(sub.dataSize - 12);
                    }
                    else if (!effect && sub.typeId == ESM::fourCC("SPIT") && sub.dataSize >= 4)
                    {
                        reader.get(spell.mType);
                        reader.skipSubRecordData(sub.dataSize - 4);
                    }
                    else if (!effect && sub.typeId == ESM::fourCC("FULL") && spell.mEffects.empty())
                        reader.getLocalizedString(spell.mName);
                    else if (!effect && sub.typeId == ESM::fourCC("EFID") && sub.dataSize == 4)
                    {
                        char code[4];
                        reader.get(code);
                        spell.mEffects.emplace_back(code, 4);
                    }
                    else
                        reader.skipSubRecordData();
                }
                if (effect)
                {
                    definition.mCode = std::move(spell.mEditorId);
                    mEffects[id] = std::move(definition);
                }
                else
                    mSpells[id] = std::move(spell);
            }

            void publish(LuaV2::RecordCatalog& records) const
            {
                static constexpr LuaV2::RecordType type{ "SPEL", "TES4SpellRecord", &LuaV2::recordBase };
                std::map<std::string, Effect> definitions;
                for (const auto& [id, effect] : mEffects)
                    definitions[effect.mCode] = effect;
                for (const auto& [id, spell] : mSpells)
                {
                    LuaV2::RecordDefinition record{ &type, id };
                    record.mName = spell.mName;
                    record.mFields["EditorId"] = spell.mEditorId;
                    record.mFields["SpellType"] = double(spell.mType);
                    auto& effects = record.mRows["Effects"];
                    for (const auto& code : spell.mEffects)
                    {
                        const auto& effect = definitions[code];
                        effects.push_back({ { "Code", code }, { "Icon", effect.mIcon },
                            { "Flags", double(effect.mFlags) }, { "AssociatedItemId", effect.mItem } });
                    }
                    records.insert(std::move(record));
                }
            }
        };

        void readProgramRecord(Reader& reader, const Tes4Index& index, LuaV2::RecordCatalog& records,
            const LuaV2::RecordType& type)
        {
            const auto id = index.key(reader.getFormIdFromHeader());
            if (reader.hdr().record.flags & Rec_Deleted)
            {
                records.erase(type, id);
                reader.skipRecordData();
                return;
            }
            reader.getRecordData();
            LuaV2::RecordDefinition record{ &type, id };
            if (reader.grp().type == Grp_TopicChild)
            {
                auto topic = ESM::FormId::fromUint32(reader.grp().label.value);
                reader.adjustFormId(topic);
                record.mFields["TopicId"] = index.key(topic);
            }
            const auto formKey = [&](ESM::FormId form) {
                return !form.isZeroOrUnset() && form.mContentFile < index.mNames.size() ? index.key(form) : std::string{};
            };
            int stage = -1;
            unsigned variable = 0;
            unsigned entry = 0, target = 0;
            LuaV2::Attributes* program = nullptr;
            unsigned char number = 0;
            int emotion = 0, intensity = 0;
            while (reader.getSubRecordHeader())
            {
                const auto tag = reader.subRecordHeader().typeId;
                const auto size = reader.subRecordHeader().dataSize;
                if (tag == ESM::fourCC("EDID") || tag == ESM::fourCC("SCVR"))
                {
                    std::string name;
                    reader.getZString(name);
                    if (tag == ESM::fourCC("EDID"))
                        record.mFields["EditorId"] = name;
                    else
                        record.mRows["Variables"].push_back({ { "Index", double(variable) }, { "Name", name } });
                }
                else if (tag == ESM::fourCC("SLSD") && size >= 4)
                {
                    std::string data(size, 0);
                    reader.get(data.data(), size);
                    std::memcpy(&variable, data.data(), 4);
                }
                else if (tag == ESM::fourCC("FULL")
                    && (type.mCollection == "DIAL" || type.mCollection == "QUST"))
                    reader.getLocalizedString(record.mName);
                else if (tag == ESM::fourCC("QSTI") && type.mCollection == "DIAL" && size == 4)
                {
                    ESM::FormId form;
                    reader.getFormId(form);
                    record.mArrays["QuestIds"].emplace_back(formKey(form));
                }
                else if ((tag == ESM::fourCC("TCLT") || tag == ESM::fourCC("TCLF")) && size == 4)
                {
                    ESM::FormId form;
                    reader.getFormId(form);
                    const auto* field = tag == ESM::fourCC("TCLT") ? "ChoiceTopicIds" : "PreviousTopicIds";
                    record.mArrays[field].emplace_back(formKey(form));
                }
                else if (tag == ESM::fourCC("INDX") && size == 2)
                {
                    std::uint16_t stageIndex;
                    reader.get(stageIndex);
                    stage = stageIndex;
                }
                else if (tag == ESM::fourCC("ICON") && type.mCollection == "QUST")
                {
                    std::string path;
                    reader.getZString(path);
                    record.mFields["QuestIcon"] = std::move(path);
                }
                else if (tag == ESM::fourCC("QSDT") && type.mCollection == "QUST" && size == 1)
                {
                    std::uint8_t flags;
                    reader.get(flags);
                    ++entry;
                    record.mRows["StageEntries"].push_back({ { "Stage", double(stage) }, { "Entry", double(entry) },
                        { "Flags", double(flags) } });
                    program = nullptr;
                }
                else if (tag == ESM::fourCC("CNAM") && type.mCollection == "QUST" && entry && !target)
                {
                    std::string text;
                    reader.getLocalizedString(text);
                    record.mRows["StageEntries"].back()["Text"] = std::move(text);
                }
                else if (tag == ESM::fourCC("SCDA"))
                {
                    std::string bytes(size, 0);
                    reader.get(bytes.data(), size);
                    program = &record.mRows["Programs"].emplace_back();
                    if (type.mCollection == "SCPT")
                    {
                        for (const auto& event : OBScript::eventHeaders(bytes))
                        {
                            auto& row = record.mRows["Events"].emplace_back();
                            row["Name"] = std::string(event.mName);
                            if (event.mFilter)
                            {
                                const auto offset = event.mName == "MenuMode" ? 0 : record.mRows["Operands"].size();
                                row["Filter"] = double(offset + event.mFilter);
                            }
                        }
                    }
                    (*program)["Bytecode"] = std::move(bytes);
                    (*program)["Stage"] = double(stage);
                    (*program)["Entry"] = double(entry);
                    (*program)["Offset"] = double(record.mRows["Operands"].size());
                }
                else if ((tag == ESM::fourCC("SCRO") || tag == ESM::fourCC("SCRV")) && size == 4 && program)
                {
                    auto& operand = record.mRows["Operands"].emplace_back();
                    if (tag == ESM::fourCC("SCRV"))
                    {
                        std::uint32_t slot;
                        reader.get(slot);
                        operand["Variable"] = double(slot);
                    }
                    else
                    {
                        ESM::FormId form;
                        reader.getFormId(form);
                        operand["Id"] = formKey(form);
                        operand["Form"] = double(form.toUint32());
                    }
                    (*program)["Count"] = double(record.mRows["Operands"].size()) - std::get<double>(program->at("Offset"));
                }
                else if ((tag == ESM::fourCC("SCRI") || tag == ESM::fourCC("QSTI")) && size == 4)
                {
                    ESM::FormId form;
                    reader.getFormId(form);
                    record.mFields[tag == ESM::fourCC("SCRI") ? "ScriptId" : "QuestId"] = formKey(form);
                }
                else if (tag == ESM::fourCC("DATA") && type.mCollection == "INFO" && size == 3)
                {
                    std::array<unsigned char, 3> data{};
                    reader.get(data);
                    record.mFields["ResponseFlags"] = double(data[2]);
                }
                else if (tag == ESM::fourCC("DATA") && type.mCollection == "QUST" && size == 2)
                {
                    std::array<unsigned char, 2> data{};
                    reader.get(data);
                    record.mFields["QuestFlags"] = double(data[0]);
                    record.mFields["Priority"] = double(data[1]);
                }
                else if (tag == ESM::fourCC("PKDT") && size == 4)
                {
                    std::array<std::uint16_t, 2> data{};
                    reader.get(data);
                    record.mFields["PackageFlags"] = double(data[0]);
                    record.mFields["PackageType"] = double(data[1] & 255);
                }
                else if (tag == ESM::fourCC("PKDT") && size == 8)
                {
                    std::array<std::uint32_t, 2> data{};
                    reader.get(data);
                    record.mFields["PackageFlags"] = double(data[0]);
                    record.mFields["PackageType"] = double(data[1] & 255);
                }
                else if ((tag == ESM::fourCC("PLDT") || tag == ESM::fourCC("PTDT")) && size == 12)
                {
                    const std::string field = tag == ESM::fourCC("PLDT") ? "Location" : "Target";
                    std::array<std::uint32_t, 3> data{};
                    reader.get(data);
                    record.mFields[field + "Type"] = double(data[0]);
                    record.mFields[field + "Radius"] = double(data[2]);
                    if (data[0] == 0)
                    {
                        auto form = ESM::FormId::fromUint32(data[1]);
                        reader.adjustFormId(form);
                        record.mFields[field + "Form"] = double(form.toUint32());
                        record.mFields[field + "Id"] = formKey(form);
                    }
                }
                else if (tag == ESM::fourCC("NAM1") && type.mCollection == "INFO")
                {
                    std::string text;
                    reader.getLocalizedString(text);
                    auto& responses = record.mArrays["Responses"];
                    responses.emplace_back(std::move(text));
                    record.mArrays["ResponseNumbers"].emplace_back(double(number ? number : responses.size()));
                    record.mArrays["ResponseEmotions"].emplace_back(double(emotion));
                    record.mArrays["ResponseIntensities"].emplace_back(double(intensity));
                    emotion = intensity = 0;
                    number = 0;
                }
                else if (reader.subRecordHeader().typeId == ESM::fourCC("TRDT")
                    && reader.subRecordHeader().dataSize == 16)
                {
                    std::array<unsigned char, 16> data{};
                    reader.get(data);
                    number = data[12];
                    std::memcpy(&emotion, data.data(), 4);
                    std::memcpy(&intensity, data.data() + 4, 4);
                }
                else if (tag == ESM::fourCC("QSTA") && type.mCollection == "QUST" && size == 8)
                {
                    ESM::FormId form;
                    reader.getFormId(form);
                    std::uint32_t flags;
                    reader.get(flags);
                    ++target;
                    program = nullptr;
                    record.mRows["Targets"].push_back({ { "Id", formKey(form) }, { "Form", double(form.toUint32()) },
                        { "Flags", double(flags & 0xff) } });
                }
                else if (tag == ESM::fourCC("PSDT") && size == 8 && type.mCollection == "PACK")
                {
                    for (const char* field : { "Month", "Weekday", "Date", "Hour" })
                    {
                        std::int8_t part;
                        reader.get(part);
                        record.mFields[field] = double(part);
                    }
                    std::int32_t hours;
                    reader.get(hours);
                    record.mFields["Duration"] = double(hours);
                }
                else if (tag == ESM::fourCC("MODL") && type.mCollection == "IDLE")
                {
                    std::string model;
                    reader.getZString(model);
                    record.mFields["Motion"] = std::move(model);
                }
                else if (tag == ESM::fourCC("ANAM") && type.mCollection == "IDLE" && size == 1)
                {
                    std::uint8_t group;
                    reader.get(group);
                    record.mFields["Group"] = double(group);
                }
                else if (tag == ESM::fourCC("DATA") && type.mCollection == "IDLE" && size == 8)
                {
                    for (const char* field : { "ParentId", "PreviousId" })
                    {
                        ESM::FormId form;
                        reader.getFormId(form);
                        record.mFields[field] = formKey(form);
                    }
                }
                else if (tag == ESM::fourCC("FLTV") && type.mCollection == "GLOB" && size == 4)
                {
                    float value;
                    reader.get(value);
                    record.mFields["Value"] = double(value);
                }
                else if ((tag == ESM::fourCC("CTDA") || tag == ESM::fourCC("CTDT")) && (size == 20 || size == 24))
                {
                    std::array<std::uint32_t, 6> words{};
                    reader.get(words.data(), size);
                    auto& row = record.mRows["TES4Conditions"].emplace_back();
                    row["Entry"] = double(target ? 0 : entry);
                    row["Target"] = double(target);
                    row["Flags"] = double(words[0] & 0xff);
                    row["FunctionId"] = double(words[2]);
                    row["Parameter1"] = double(words[3]);
                    row["Parameter2"] = double(words[4]);
                    const auto operand = [&](const std::string& field, std::uint32_t raw) {
                        auto form = ESM::FormId::fromUint32(raw);
                        if (raw != 0)
                            reader.adjustFormId(form);
                        row[field] = double(form.toUint32());
                        row[field + "Id"] = formKey(form);
                    };
                    if (words[0] & CTF_UseGlobal)
                        operand("Global", words[1]);
                    else
                        row["Comparison"] = double(std::bit_cast<float>(words[1]));
                    const auto mask = OBScript::signature(words[2]).mFormOperands;
                    if (mask & 1)
                        operand("Form", words[3]);
                    if (mask & 2)
                        operand("SecondForm", words[4]);
                }
                else
                    reader.skipSubRecordData();
            }
            records.insert(std::move(record));
        }

        // Resolve cross-file region overrides only after all plugins have been read.
        // Keep exterior metadata separate from the interior placement stream.
        struct EnvironmentIndex
        {
            struct Exterior
            {
                ESM::FormId mWorld;
                int mX, mY;
                std::string mEditorId, mName;
                std::vector<ESM::FormId> mRegions;
            };
            std::unordered_map<ESM::FormId, Region> mRegions;
            std::unordered_map<ESM::FormId, Exterior> mCells;

            void publish(const Tes4Index& index, LuaV2::RecordCatalog& records) const
            {
                static const LuaV2::RecordType regionType{ "REGN", "TES4RegionRecord", &LuaV2::recordBase };
                static const LuaV2::RecordType cellType{ "CELL", "TES4ExteriorCellRecord", &LuaV2::recordBase };
                for (const auto& [id, region] : mRegions)
                {
                    LuaV2::RecordDefinition record{ &regionType, index.key(id) };
                    record.mName = region.mMapName;
                    record.mFields["EditorId"] = region.mEditorId;
                    if (region.mWorldId.mIndex)
                        record.mFields["WorldspaceId"] = index.key(region.mWorldId);
                    auto& sounds = record.mRows["Sounds"];
                    for (const auto& sound : region.mSounds)
                        if (!sound.mSound.isZeroOrUnset())
                            sounds.push_back({ { "SoundId", index.key(sound.mSound) },
                                { "WeatherFlags", double(sound.mFlags) }, { "Chance", double(sound.mChance) } });
                    records.insert(std::move(record));
                }
                const auto lookup = [&](ESM::FormId id) -> const Region* {
                    const auto it = mRegions.find(id);
                    return it == mRegions.end() ? nullptr : &it->second;
                };
                for (const auto& [id, cell] : mCells)
                {
                    LuaV2::RecordDefinition record{ &cellType, index.key(id) };
                    record.mName = cell.mName;
                    record.mFields["EditorId"] = cell.mEditorId;
                    record.mFields["GridX"] = double(cell.mX);
                    record.mFields["GridY"] = double(cell.mY);
                    record.mFields["WorldspaceId"] = index.key(cell.mWorld);
                    auto& refs = record.mArrays["RegionIds"];
                    for (const auto ref : cell.mRegions)
                        if (!ref.isZeroOrUnset())
                            refs.emplace_back(index.key(ref));
                    const auto select = [&](Region::RegionDataType type, const char* field) {
                        if (const auto* region = Region::select(cell.mRegions, type, lookup))
                        {
                            record.mFields[field] = index.key(region->mId);
                            if (type == Region::RDAT_Map && record.mName.empty())
                                record.mName = region->mMapName;
                        }
                    };
                    select(Region::RDAT_Map, "MapRegionId");
                    select(Region::RDAT_Sound, "SoundRegionId");
                    select(Region::RDAT_Weather, "WeatherRegionId");
                    records.insert(std::move(record));
                }
            }
        };

        void readCell(Reader& reader, Tes4Index& index)
        {
            const auto id = reader.getFormIdFromHeader();
            if (reader.hdr().record.flags & Rec_Deleted)
            {
                index.mInteriors.erase(id);
                reader.skipRecordData();
                return;
            }
            reader.getRecordData();
            Cell cell{};
            cell.load(reader);
            if (cell.isExterior())
            {
                index.mInteriors.erase(id);
                return;
            }
            Tes4Interior interior{ cell.mEditorId, cell.mFullName, cell.mLighting };
            if (cell.mCellFlags & CELL_HasWater)
                interior.mWater = cell.mWaterHeight;
            index.mInteriors.insert_or_assign(id, std::move(interior));
        }

        bool readRecord(Reader& reader, Tes4Index& index, LuaV2::RecordCatalog& records, std::size_t file,
            bool interiors, bool worldGroup)
        {
            const auto& header = reader.hdr().record;
            switch (header.typeId)
            {
                case ESM::fourCC("SKIL"):
                    readSkill(reader, index, records);
                    break;
                case REC_GMST:
                {
                    // Settings override by editor ID, including definitions without a master FormID.
                    static constexpr LuaV2::RecordType type{ "GameSettings", "GameSettingRecord", &LuaV2::recordBase };
                    reader.getRecordData();
                    GameSetting setting{};
                    setting.load(reader);
                    if (setting.mEditorId.empty())
                        break;
                    if (setting.mFlags & Rec_Deleted)
                    {
                        records.erase(type, setting.mEditorId);
                        break;
                    }
                    LuaV2::RecordDefinition record{ &type, setting.mEditorId };
                    std::visit([&](const auto& value) {
                        using T = std::decay_t<decltype(value)>;
                        if constexpr (std::is_arithmetic_v<T>)
                        {
                            if (std::isfinite(double(value)))
                                record.mFields["Value"] = double(value);
                        }
                        else if constexpr (std::is_same_v<T, std::string>)
                            record.mFields["Value"] = value;
                    }, setting.mData);
                    records.insert(std::move(record));
                    break;
                }
                case REC_INFO:
                {
                    static constexpr LuaV2::RecordType type{ "INFO", "DialogueInfoRecord", &LuaV2::recordBase };
                    readProgramRecord(reader, index, records, type);
                    break;
                }
                case REC_DIAL:
                {
                    static constexpr LuaV2::RecordType type{ "DIAL", "DialogueRecord", &LuaV2::recordBase };
                    readProgramRecord(reader, index, records, type);
                    break;
                }
                case REC_SCPT:
                {
                    static constexpr LuaV2::RecordType type{ "SCPT", "TES4ScriptRecord", &LuaV2::recordBase };
                    readProgramRecord(reader, index, records, type);
                    break;
                }
                case REC_QUST:
                {
                    static constexpr LuaV2::RecordType type{ "QUST", "TES4QuestRecord", &LuaV2::recordBase };
                    readProgramRecord(reader, index, records, type);
                    break;
                }
                case REC_IDLE:
                {
                    static constexpr LuaV2::RecordType type{ "IDLE", "TES4IdleRecord", &LuaV2::recordBase };
                    readProgramRecord(reader, index, records, type);
                    break;
                }
                case REC_GLOB:
                {
                    static constexpr LuaV2::RecordType type{ "GLOB", "TES4GlobalRecord", &LuaV2::recordBase };
                    readProgramRecord(reader, index, records, type);
                    break;
                }
                case REC_CLAS:
                {
                    static constexpr LuaV2::RecordType type{ "CLAS", "TES4ClassRecord", &LuaV2::recordBase };
                    readProgramRecord(reader, index, records, type);
                    break;
                }
                case REC_PACK:
                {
                    static constexpr LuaV2::RecordType type{ "PACK", "TES4PackageRecord", &LuaV2::recordBase };
                    readProgramRecord(reader, index, records, type);
                    break;
                }
                case REC_CELL:
                    if (!interiors || worldGroup)
                        return false;
                    readCell(reader, index);
                    break;
                case REC_REFR:
                case REC_ACHR:
                case REC_ACRE:
                case REC_PGRD:
                {
                    if (!interiors)
                        return false;
                    const auto id = reader.getFormIdFromHeader();
                    const auto& group = reader.grp();
                    if (group.type != Grp_CellPersistentChild && group.type != Grp_CellTemporaryChild
                        && group.type != Grp_CellVisibleDistChild && group.type != Grp_CellChild)
                        throw std::runtime_error("Missing cell group for " + index.key(id));
                    // ReaderUtils already remapped the group label. Overrides need not repeat the parent CELL.
                    const auto cell = ESM::FormId::fromUint32(group.label.value);
                    index.mLocations.insert_or_assign(id,
                        Tes4Location{ cell, file, reader.groupedRecordOffset(), header.typeId,
                            (header.flags & Rec_Deleted) != 0 });
                    return false;
                }
                case REC_STAT:
                    readBase<Static>(reader, index, records);
                    break;
                case REC_ACTI:
                    readBase<Activator>(reader, index, records);
                    break;
                case REC_DOOR:
                    readBase<Door>(reader, index, records);
                    break;
                case REC_KEYM:
                    readBase<Key>(reader, index, records, LuaV2::itemRecord);
                    break;
                case REC_LIGH:
                    readBase<Light>(reader, index, records);
                    break;
                case REC_CONT:
                    readBase<Container>(reader, index, records);
                    break;
                case REC_FURN:
                    readBase<Furniture>(reader, index, records);
                    break;
                case REC_NPC_:
                    readBase<Npc>(reader, index, records, LuaV2::actorRecord);
                    break;
                case REC_CREA:
                    readBase<Creature>(reader, index, records, LuaV2::actorRecord);
                    break;
                case REC_MISC:
                    readBase<MiscItem>(reader, index, records, LuaV2::itemRecord);
                    break;
                case REC_WEAP:
                    readBase<Weapon>(reader, index, records, LuaV2::itemRecord);
                    break;
                case REC_CLOT:
                    readBase<Clothing>(reader, index, records, LuaV2::itemRecord);
                    break;
                case REC_RACE:
                    readBase<Race>(reader, index, records, LuaV2::recordBase);
                    break;
                case REC_HAIR:
                    readBase<Hair>(reader, index, records, LuaV2::recordBase);
                    break;
                case REC_EYES:
                    readBase<Eyes>(reader, index, records, LuaV2::recordBase);
                    break;
                case REC_ARMO:
                    readBase<Armor>(reader, index, records, LuaV2::itemRecord);
                    break;
                case REC_INGR:
                    readBase<Ingredient>(reader, index, records, LuaV2::itemRecord);
                    break;
                case REC_SOUN:
                    readBase<Sound>(reader, index, records, LuaV2::recordBase);
                    break;
                case REC_ALCH:
                    readBase<Potion>(reader, index, records, LuaV2::itemRecord);
                    break;
                case REC_AMMO:
                    readBase<Ammunition>(reader, index, records, LuaV2::itemRecord);
                    break;
                case REC_APPA:
                    readBase<Apparatus>(reader, index, records, LuaV2::itemRecord);
                    break;
                case REC_BOOK:
                    readBase<Book>(reader, index, records, LuaV2::itemRecord);
                    break;
                case REC_SGST:
                    readBase<SigilStone>(reader, index, records, LuaV2::itemRecord);
                    break;
                case REC_SLGM:
                    readBase<SoulGem>(reader, index, records, LuaV2::itemRecord);
                    break;
                case REC_LVLI:
                    readBase<LevelledItem>(reader, index, records, LuaV2::recordBase);
                    break;
                case REC_SBSP:
                case REC_FLOR:
                case REC_GRAS:
                case REC_LVLC:
                case REC_LVLN:
                case REC_TREE:
                    if (interiors)
                    {
                        if (header.flags & Rec_Deleted)
                            index.mUnsupportedBases.erase(reader.getFormIdFromHeader());
                        else
                            index.mUnsupportedBases.insert_or_assign(reader.getFormIdFromHeader(), header.typeId);
                    }
                    return false;
                default:
                    return false;
            }
            return true;
        }
    }

    std::string Tes4Index::key(ESM::FormId id) const
    {
        return mNames.at(id.mContentFile) + ":" + ESM::FormId{ id.mIndex, 0 }.toString();
    }

    const Tes4Interior* Tes4Index::findCell(std::string_view name) const
    {
        const auto it = mCells.find(Misc::StringUtils::lowerCase(name));
        return it == mCells.end() ? nullptr : &mInteriors.at(it->second);
    }

    std::shared_ptr<const Tes4Index> loadTes4Index(std::span<const std::filesystem::path> files,
        const std::function<void(std::size_t, float)>& progress, bool interiors)
    {
        std::shared_ptr<Tes4Index> index;
        std::shared_ptr<LuaV2::RecordCatalog> records;
        EnvironmentIndex environment;
        std::vector<std::string> responseOrder;
        std::unordered_set<std::string> seenResponses;
        MagicIndex magic;
        ToUTF8::Utf8Encoder encoder(ToUTF8::WINDOWS_1252);
        for (std::size_t file = 0; file < files.size(); ++file)
        {
            const auto& path = files[file];
            if (Misc::StringUtils::ciEqual(Files::pathToUnicodeString(path.extension()), ".nscripts"))
                continue;
            auto stream = Files::openBinaryInputFileStream(path);
            if (ESM::readFormat(*stream) != ESM::Format::Tes4)
            {
                if (index)
                    throw std::runtime_error("Mixed TES3 and TES4 world content is unsupported");
                return {};
            }
            if (!index)
            {
                if (files.size() > 255)
                    throw std::runtime_error("TES4 supports at most 255 content indices");
                index = std::make_shared<Tes4Index>();
                index->mFiles.assign(files.begin(), files.end());
                index->mNames.resize(files.size());
            }
            stream->seekg(0);
            const auto name = Misc::StringUtils::lowerCase(Files::pathToUnicodeString(path.filename()));
            Reader reader(std::move(stream), path, nullptr, &encoder.getStatelessEncoder());
            reader.setModIndex(static_cast<std::uint32_t>(file));
            reader.updateModIndices(index->mIndices);
            const auto format
                = ESM::getGameFormat(reader.esmVersion(), reader.headerFormVersion(), reader.getGameFiles(), {});
            if (format != ESM::GameFormat::TES4)
                throw std::runtime_error("Unsupported ESM4 game format for " + name);
            if (!records)
            {
                records = std::make_shared<LuaV2::RecordCatalog>(LuaV2::sessionRulesFor(format));
                index->mRecords = records;
                if (!records->sessionRules())
                    throw std::runtime_error("Missing game session registration");
                index->mMechanisms = records->sessionRules()->mechanisms();
            }
            reader.setGameFormat(format);
            index->mNames[file] = name;
            if (!index->mIndices.emplace(name, static_cast<int>(file)).second)
                throw std::runtime_error("Duplicate TES4 plugin " + name);
            bool worldGroup = false;
            std::size_t count = 0;
            ReaderUtils::readAll(
                reader,
                [&](Reader& source) {
                    if (progress && ++count % 1024 == 0)
                        progress(file, static_cast<float>(source.getFileOffset()) / source.getFileSize());
                    const auto& header = source.hdr().record;
                    if (header.typeId == REC_SPEL || header.typeId == REC_MGEF)
                    {
                        magic.read(source, *index);
                        return true;
                    }
                    if (header.typeId == REC_REGN || (header.typeId == REC_CELL && worldGroup))
                    {
                        const auto id = source.getFormIdFromHeader();
                        if (header.flags & Rec_Deleted)
                        {
                            if (header.typeId == REC_REGN)
                                environment.mRegions.erase(id);
                            else
                            {
                                environment.mCells.erase(id);
                                index->mExteriorWorlds.erase(id);
                            }
                            return false;
                        }
                        source.getRecordData();
                        if (header.typeId == REC_REGN)
                        {
                            Region region{};
                            region.load(source);
                            environment.mRegions.insert_or_assign(id, std::move(region));
                        }
                        else
                        {
                            Cell cell{};
                            cell.load(source);
                            if (interiors && !source.currWorld().isZeroOrUnset())
                                index->mExteriorWorlds[id] = source.currWorld();
                            if (cell.isExterior() && !source.currWorld().isZeroOrUnset())
                                environment.mCells.insert_or_assign(id,
                                    EnvironmentIndex::Exterior{ source.currWorld(), cell.mX, cell.mY,
                                        std::move(cell.mEditorId), std::move(cell.mFullName),
                                        std::move(cell.mRegions) });
                        }
                        return true;
                    }
                    if (header.typeId == REC_INFO)
                    {
                        const auto key = index->key(source.getFormIdFromHeader());
                        if (seenResponses.insert(key).second)
                            responseOrder.push_back(key);
                    }
                    return readRecord(source, *index, *records, file, interiors, worldGroup);
                },
                [&](Reader& source) {
                    if (source.hdr().group.type == Grp_RecordType)
                        worldGroup = source.hdr().group.label.value == REC_WRLD;
                    if (source.hdr().group.type == Grp_WorldChild)
                    {
                        auto id = ESM::FormId::fromUint32(source.hdr().group.label.value);
                        source.adjustFormId(id);
                        source.setCurrWorld(id);
                    }
                });
            if (progress)
                progress(file, 1.f);
        }
        if (!index)
            return {};
        // Collect effective INFO records after all plugin overrides and deletions.
        static constexpr LuaV2::RecordType topicType{ "DIAL", "DialogueRecord", &LuaV2::recordBase };
        std::map<std::string, std::vector<LuaV2::Value>> topics;
        // First matching INFO wins. Preserve authored order rather than sorting by FormID.
        for (const auto& key : responseOrder)
        {
            const auto* info = records->find(key, "INFO");
            if (!info)
                continue;
            if (const auto it = info->mFields.find("TopicId"); it != info->mFields.end())
                topics[std::get<std::string>(it->second)].emplace_back(info->mId);
        }
        for (auto& [id, ids] : topics)
        {
            LuaV2::RecordDefinition topic{ &topicType, id };
            if (const auto* original = records->find(id, "DIAL"))
            {
                topic = *original;
            }
            topic.mArrays["InfoIds"] = std::move(ids);
            records->insert(std::move(topic));
        }
        magic.publish(*records);
        environment.publish(*index, *records);
        for (const auto& [id, location] : index->mLocations)
            if (auto it = index->mInteriors.find(location.mCell); it != index->mInteriors.end())
                it->second.mChildren.push_back(id);
        for (auto& [id, cell] : index->mInteriors)
        {
            const auto key = index->key(id);
            index->mCells.emplace(key, id);
            if (cell.mEditorId.empty())
                cell.mEditorId = key;
            else
                index->mCells.insert_or_assign(Misc::StringUtils::lowerCase(cell.mEditorId), id);
            static constexpr LuaV2::RecordType type{ "CELL", "TES4InteriorCellRecord", &LuaV2::recordBase };
            LuaV2::RecordDefinition definition{ &type, key };
            definition.mFields["EditorId"] = cell.mEditorId;
            records->insert(std::move(definition));
            std::ranges::sort(cell.mChildren, [&](ESM::FormId a, ESM::FormId b) {
                if (a.mContentFile != b.mContentFile)
                    return index->mNames[a.mContentFile] < index->mNames[b.mContentFile];
                return a.mIndex < b.mIndex;
            });
        }
        return index;
    }
}
