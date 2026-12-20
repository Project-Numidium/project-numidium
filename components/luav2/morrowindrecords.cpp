#include "morrowindrecords.hpp"
#include "recordservice.hpp"
#include "content.hpp"

#include <components/lua/binding.hpp>
#include <stdexcept>

namespace LuaV2::MorrowindRecords
{
    namespace
    {
        void addEnum(lua_State* lua, const char* name, std::initializer_list<const char*> members)
        {
            lua_createtable(lua, 0, static_cast<int>(members.size()));
            int index = 0;
            for (const auto* member : members)
            {
                lua_pushinteger(lua, index++);
                lua_setfield(lua, -2, member);
            }
            lua_setreadonly(lua, -1, true);
            lua_setfield(lua, -2, name);
        }
    }

    namespace
    {
        constexpr const RecordType* types[] = {
            &Apparatus,
            &Armor,
            &Book,
            &Clothing,
            &Ingredient,
            &Light,
            &Lockpick,
            &Miscellaneous,
            &Potion,
            &Probe,
            &Repair,
            &Weapon,
            &NPC,
            &Creature,
            &Activator,
            &Container,
            &Door,
            &Static,
            &Spell,
            &Enchantment,
            &MagicEffect,
            &Sound,
            &Race,
            &Class,
            &BirthSign,
            &Faction,
            &Skill,
            &BodyPart,
            &LeveledItem,
            &LeveledCreature,
            &Cell,
            &Region,
            &Global,
            &GameSetting,
            &Script,
            &StartScript,
            &SoundGenerator,
            &LandTexture,
            &Land,
            &Pathgrid,
            &Dialogue,
            &DialogueInfo,
        };
    }

    const RecordType& collectionType(std::string_view name)
    {
        for (const auto* type : types)
            if (type->mCollection == name)
                return *type;
        throw std::invalid_argument("Unknown record collection");
    }

    void pushWeatherProfiles(lua_State* lua)
    {
        // Standalone CLIENT sessions do not share the renderer's preparation pass.
        if (lua_getfield(lua, LUA_REGISTRYINDEX, "Numidium.Tes3Defaults") == LUA_TNIL)
        {
            lua_pop(lua, 1);
            lua_newtable(lua);
            prepareTes3Content(lua);
        }
        lua_getfield(lua, -1, "WeatherProfiles");
        lua_remove(lua, -2);
    }

    void pushCollections(lua_State* lua, WorldBindings& view)
    {
        RecordService::pushCollections(lua, view, types);
        lua_setreadonly(lua, -1, false);
        pushWeatherProfiles(lua);
        lua_setfield(lua, -2, "Weathers");
        lua_setreadonly(lua, -1, true);
    }

    void pushEnums(lua_State* lua)
    {
        lua_newtable(lua);
        addEnum(lua, "ClothingType",
            { "Pants", "Shoes", "Shirt", "Belt", "Robe", "RightGlove", "LeftGlove", "Skirt", "Ring", "Amulet" });
        addEnum(lua, "ArmorType",
            { "Helmet", "Cuirass", "LeftPauldron", "RightPauldron", "Greaves", "Boots", "LeftGauntlet", "RightGauntlet",
                "Shield", "LeftBracer", "RightBracer" });
        addEnum(lua, "ApparatusType", { "MortarPestle", "Alembic", "Calcinator", "Retort" });
        addEnum(lua, "WeaponType",
            { "ShortBladeOneHand", "LongBladeOneHand", "LongBladeTwoHand", "BluntOneHand", "BluntTwoClose",
                "BluntTwoWide", "SpearTwoWide", "AxeOneHand", "AxeTwoHand", "MarksmanBow", "MarksmanCrossbow",
                "MarksmanThrown", "Arrow", "Bolt" });
        addEnum(lua, "EffectRange", { "Self", "Touch", "Target" });
        addEnum(lua, "EnchantmentType", { "CastOnce", "WhenStrikes", "WhenUsed", "ConstantEffect" });
        addEnum(lua, "SpellType", { "Spell", "Ability", "BlightDisease", "CommonDisease", "Curse", "Power" });
        addEnum(lua, "Specialization", { "Combat", "Magic", "Stealth" });
        lua_setreadonly(lua, -1, true);
    }

}
