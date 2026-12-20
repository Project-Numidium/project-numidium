#ifndef NUMIDIUM_COMPONENTS_LUAV2_MORROWINDRECORDS_H
#define NUMIDIUM_COMPONENTS_LUAV2_MORROWINDRECORDS_H

#include "recordcatalog.hpp"

struct lua_State;

namespace LuaV2
{
    class WorldBindings;
    namespace MorrowindRecords
    {
        inline constexpr RecordType Apparatus{ "Apparatus", "ApparatusRecord", &itemRecord };
        inline constexpr RecordType Armor{ "Armor", "ArmorRecord", &itemRecord };
        inline constexpr RecordType Book{ "Books", "BookRecord", &itemRecord };
        inline constexpr RecordType Clothing{ "Clothing", "ClothingRecord", &itemRecord };
        inline constexpr RecordType Ingredient{ "Ingredients", "IngredientRecord", &itemRecord };
        inline constexpr RecordType Light{ "Lights", "LightRecord", &itemRecord };
        inline constexpr RecordType Lockpick{ "Lockpicks", "LockpickRecord", &itemRecord };
        inline constexpr RecordType Miscellaneous{ "Miscellaneous", "MiscellaneousRecord", &itemRecord };
        inline constexpr RecordType Potion{ "Potions", "PotionRecord", &itemRecord };
        inline constexpr RecordType Probe{ "Probes", "ProbeRecord", &itemRecord };
        inline constexpr RecordType Repair{ "RepairTools", "RepairRecord", &itemRecord };
        inline constexpr RecordType Weapon{ "Weapons", "WeaponRecord", &itemRecord };
        inline constexpr RecordType NPC{ "NPCs", "NPCRecord", &actorRecord };
        inline constexpr RecordType Creature{ "Creatures", "CreatureRecord", &actorRecord };
        inline constexpr RecordType Activator{ "Activators", "ActivatorRecord", &worldObjectRecord };
        inline constexpr RecordType Container{ "Containers", "ContainerRecord", &worldObjectRecord };
        inline constexpr RecordType Door{ "Doors", "DoorRecord", &worldObjectRecord };
        inline constexpr RecordType Static{ "Statics", "StaticRecord", &worldObjectRecord };
        inline constexpr RecordType Spell{ "Spells", "SpellRecord", &recordBase };
        inline constexpr RecordType Enchantment{ "Enchantments", "EnchantmentRecord", &recordBase };
        inline constexpr RecordType MagicEffect{ "MagicEffects", "MagicEffectRecord", &recordBase };
        inline constexpr RecordType Sound{ "Sounds", "SoundRecord", &recordBase };
        inline constexpr RecordType Race{ "Races", "RaceRecord", &recordBase };
        inline constexpr RecordType Class{ "Classes", "ClassRecord", &recordBase };
        inline constexpr RecordType BirthSign{ "BirthSigns", "BirthSignRecord", &recordBase };
        inline constexpr RecordType Faction{ "Factions", "FactionRecord", &recordBase };
        inline constexpr RecordType Skill{ "Skills", "SkillRecord", &recordBase };
        inline constexpr RecordType BodyPart{ "BodyParts", "BodyPartRecord", &recordBase };
        inline constexpr RecordType LeveledItem{ "LeveledItems", "LeveledItemRecord", &recordBase };
        inline constexpr RecordType LeveledCreature{ "LeveledCreatures", "LeveledCreatureRecord", &recordBase };
        inline constexpr RecordType Cell{ "Cells", "CellRecord", &recordBase };
        inline constexpr RecordType Region{ "Regions", "RegionRecord", &recordBase };
        inline constexpr RecordType Global{ "Globals", "GlobalRecord", &recordBase };
        inline constexpr RecordType GameSetting{ "GameSettings", "GameSettingRecord", &recordBase };
        inline constexpr RecordType Script{ "Scripts", "ScriptRecord", &recordBase };
        inline constexpr RecordType StartScript{ "StartScripts", "StartScriptRecord", &recordBase };
        inline constexpr RecordType SoundGenerator{ "SoundGenerators", "SoundGeneratorRecord", &recordBase };
        inline constexpr RecordType LandTexture{ "LandTextures", "LandTextureRecord", &recordBase };
        inline constexpr RecordType Land{ "Lands", "LandRecord", &recordBase };
        inline constexpr RecordType Pathgrid{ "Pathgrids", "PathgridRecord", &recordBase };
        inline constexpr RecordType Dialogue{ "Dialogues", "DialogueRecord", &recordBase };
        inline constexpr RecordType DialogueInfo{ "DialogueInfos", "DialogueInfoRecord", &recordBase };

        const RecordType& collectionType(std::string_view name);
        void pushWeatherProfiles(lua_State* lua);
        void pushCollections(lua_State* lua, WorldBindings& view);
        void pushEnums(lua_State* lua);
    }
}

#endif
