#include "types.hpp"
#include "../nativefunction.hpp"

#include <components/lua/luastate.hpp>
#include <components/misc/resourcehelpers.hpp>

namespace MWLua
{
    namespace ObjectTypeName
    {
        // Names of object types in Lua.
        // These names are part of Project Numidium Lua API.
        constexpr std::string_view Actor = "Actor"; // base type for NPC, Creature, Player
        constexpr std::string_view Item = "Item"; // base type for all items
        constexpr std::string_view Lockable = "Lockable"; // base type for doors and containers

        constexpr std::string_view Activator = "Activator";
        constexpr std::string_view Armor = "Armor";
        constexpr std::string_view BodyPart = "BodyPart";
        constexpr std::string_view Book = "Book";
        constexpr std::string_view Clothing = "Clothing";
        constexpr std::string_view Container = "Container";
        constexpr std::string_view Creature = "Creature";
        constexpr std::string_view Door = "Door";
        constexpr std::string_view Ingredient = "Ingredient";
        constexpr std::string_view LevelledCreature = "LevelledCreature";
        constexpr std::string_view Light = "Light";
        constexpr std::string_view MiscItem = "Miscellaneous";
        constexpr std::string_view NPC = "NPC";
        constexpr std::string_view Player = "Player";
        constexpr std::string_view Potion = "Potion";
        constexpr std::string_view Static = "Static";
        constexpr std::string_view Weapon = "Weapon";
        constexpr std::string_view Apparatus = "Apparatus";
        constexpr std::string_view Lockpick = "Lockpick";
        constexpr std::string_view Probe = "Probe";
        constexpr std::string_view Repair = "Repair";
        constexpr std::string_view Marker = "Marker";

        constexpr std::string_view ESM4Activator = "ESM4Activator";
        constexpr std::string_view ESM4Ammunition = "ESM4Ammunition";
        constexpr std::string_view ESM4Armor = "ESM4Armor";
        constexpr std::string_view ESM4Book = "ESM4Book";
        constexpr std::string_view ESM4Clothing = "ESM4Clothing";
        constexpr std::string_view ESM4Container = "ESM4Container";
        constexpr std::string_view ESM4Door = "ESM4Door";
        constexpr std::string_view ESM4Flora = "ESM4Flora";
        constexpr std::string_view ESM4Furniture = "ESM4Furniture";
        constexpr std::string_view ESM4Ingredient = "ESM4Ingredient";
        constexpr std::string_view ESM4ItemMod = "ESM4ItemMod";
        constexpr std::string_view ESM4Light = "ESM4Light";
        constexpr std::string_view ESM4MiscItem = "ESM4Miscellaneous";
        constexpr std::string_view ESM4MovableStatic = "ESM4MovableStatic";
        constexpr std::string_view ESM4Potion = "ESM4Potion";
        constexpr std::string_view ESM4Static = "ESM4Static";
        constexpr std::string_view ESM4StaticCollection = "ESM4StaticCollection";
        constexpr std::string_view ESM4Terminal = "ESM4Terminal";
        constexpr std::string_view ESM4Tree = "ESM4Tree";
        constexpr std::string_view ESM4Weapon = "ESM4Weapon";
    }

    namespace
    {
        const static std::unordered_map<ESM::RecNameInts, std::string_view> luaObjectTypeInfo = {
            { ESM::REC_INTERNAL_PLAYER, ObjectTypeName::Player },
            { ESM::REC_INTERNAL_MARKER, ObjectTypeName::Marker },
            { ESM::REC_ACTI, ObjectTypeName::Activator },
            { ESM::REC_ARMO, ObjectTypeName::Armor },
            { ESM::REC_BODY, ObjectTypeName::BodyPart },
            { ESM::REC_BOOK, ObjectTypeName::Book },
            { ESM::REC_CLOT, ObjectTypeName::Clothing },
            { ESM::REC_CONT, ObjectTypeName::Container },
            { ESM::REC_CREA, ObjectTypeName::Creature },
            { ESM::REC_DOOR, ObjectTypeName::Door },
            { ESM::REC_INGR, ObjectTypeName::Ingredient },
            { ESM::REC_LEVC, ObjectTypeName::LevelledCreature },
            { ESM::REC_LIGH, ObjectTypeName::Light },
            { ESM::REC_MISC, ObjectTypeName::MiscItem },
            { ESM::REC_NPC_, ObjectTypeName::NPC },
            { ESM::REC_ALCH, ObjectTypeName::Potion },
            { ESM::REC_STAT, ObjectTypeName::Static },
            { ESM::REC_WEAP, ObjectTypeName::Weapon },
            { ESM::REC_APPA, ObjectTypeName::Apparatus },
            { ESM::REC_LOCK, ObjectTypeName::Lockpick },
            { ESM::REC_PROB, ObjectTypeName::Probe },
            { ESM::REC_REPA, ObjectTypeName::Repair },

            { ESM::REC_ACTI4, ObjectTypeName::ESM4Activator },
            { ESM::REC_AMMO4, ObjectTypeName::ESM4Ammunition },
            { ESM::REC_ARMO4, ObjectTypeName::ESM4Armor },
            { ESM::REC_BOOK4, ObjectTypeName::ESM4Book },
            { ESM::REC_CLOT4, ObjectTypeName::ESM4Clothing },
            { ESM::REC_CONT4, ObjectTypeName::ESM4Container },
            { ESM::REC_DOOR4, ObjectTypeName::ESM4Door },
            { ESM::REC_FLOR4, ObjectTypeName::ESM4Flora },
            { ESM::REC_FURN4, ObjectTypeName::ESM4Furniture },
            { ESM::REC_INGR4, ObjectTypeName::ESM4Ingredient },
            { ESM::REC_IMOD4, ObjectTypeName::ESM4ItemMod },
            { ESM::REC_LIGH4, ObjectTypeName::ESM4Light },
            { ESM::REC_MISC4, ObjectTypeName::ESM4MiscItem },
            { ESM::REC_MSTT4, ObjectTypeName::ESM4MovableStatic },
            { ESM::REC_ALCH4, ObjectTypeName::ESM4Potion },
            { ESM::REC_STAT4, ObjectTypeName::ESM4Static },
            { ESM::REC_SCOL4, ObjectTypeName::ESM4StaticCollection },
            { ESM::REC_TERM4, ObjectTypeName::ESM4Terminal },
            { ESM::REC_TREE4, ObjectTypeName::ESM4Tree },
            { ESM::REC_WEAP4, ObjectTypeName::ESM4Weapon },
        };
    }

    unsigned int getLiveCellRefType(const MWWorld::LiveCellRefBase* ref)
    {
        if (ref == nullptr)
            throw std::runtime_error("Can't get type name from an empty object.");
        const ESM::RefId& id = ref->mRef.getRefId();
        if (id == "Player")
            return ESM::REC_INTERNAL_PLAYER;
        if (Misc::ResourceHelpers::isHiddenMarker(id))
            return ESM::REC_INTERNAL_MARKER;
        return ref->getType();
    }

    std::string_view getLuaObjectTypeName(ESM::RecNameInts type, std::string_view fallback)
    {
        auto it = luaObjectTypeInfo.find(type);
        if (it != luaObjectTypeInfo.end())
            return it->second;
        else
            return fallback;
    }

    std::string_view getLuaObjectTypeName(const MWWorld::Ptr& ptr)
    {
        return getLuaObjectTypeName(
            static_cast<ESM::RecNameInts>(getLiveCellRefType(ptr.mRef)), /*fallback=*/ptr.getTypeDescription());
    }

    const MWWorld::Ptr& verifyType(ESM::RecNameInts recordType, const MWWorld::Ptr& ptr)
    {
        if (ptr.getType() != recordType)
        {
            std::string msg = "Requires type '";
            msg.append(getLuaObjectTypeName(recordType));
            msg.append("', but applied to ");
            msg.append(ptr.toString());
            throw std::runtime_error(msg);
        }
        return ptr;
    }

    namespace
    {
        void pushTypeMapping(lua_State* lua, const char* key)
        {
            lua_getfield(lua, LUA_REGISTRYINDEX, key);
            if (lua_isnil(lua, -1))
            {
                lua_pop(lua, 1);
                lua_newtable(lua);
                lua_pushvalue(lua, -1);
                lua_setfield(lua, LUA_REGISTRYINDEX, key);
            }
        }
    }

    void pushTypeToPackageTable(lua_State* lua)
    {
        pushTypeMapping(lua, "Numidium.TypeToPackage");
    }

    void pushPackageToTypeTable(lua_State* lua)
    {
        pushTypeMapping(lua, "Numidium.PackageToType");
    }

    void pushTypesPackage(const Context& context)
    {
        lua_State* lua = context.mLua->unsafeState();
        constexpr char packageKey[] = "Numidium.Types";
        lua_getfield(lua, LUA_REGISTRYINDEX, packageKey);
        if (!lua_isnil(lua, -1))
            return;
        lua_pop(lua, 1);

        lua_newtable(lua);
        const int types = lua_gettop(lua);
        auto addType = [&](std::string_view name, std::vector<ESM::RecNameInts> recTypes,
                           std::optional<std::string_view> base = std::nullopt) {
            lua_newtable(lua);
            if (base)
            {
                LuaUtil::Binding::pushString(lua, *base);
                lua_rawget(lua, types);
                lua_pushvalue(lua, -1);
                lua_setfield(lua, -3, "baseType");
                lua_newtable(lua);
                lua_pushvalue(lua, -2);
                lua_setfield(lua, -2, "__index");
                lua_remove(lua, -2);
                lua_setmetatable(lua, -2);
            }
            Native::bind(lua, "objectIsInstance", [recTypes = std::move(recTypes)](const Object& object) {
                const unsigned int type = getLiveCellRefType(object.ptr().mRef);
                return std::ranges::find(recTypes, type) != recTypes.end();
            });

            lua_pushvalue(lua, -1);
            LuaUtil::wrapReadOnly(lua);
            lua_getmetatable(lua, -1);
            Native::bind(lua, "__tostring", [name] { return name; });
            lua_pop(lua, 1);
            LuaUtil::Binding::pushString(lua, name);
            lua_insert(lua, -2);
            lua_rawset(lua, types);
        };
        auto add = [&](auto init, std::string_view name, std::vector<ESM::RecNameInts> recTypes,
                       std::optional<std::string_view> base = std::nullopt) {
            addType(name, std::move(recTypes), base);
            if constexpr (std::is_invocable_v<decltype(init), lua_State*, const Context&>)
                init(lua, context);
            else
                init(lua);
            lua_pop(lua, 1);
        };
        auto addEmpty = [&](std::string_view name, std::vector<ESM::RecNameInts> recTypes) {
            addType(name, std::move(recTypes));
            lua_pop(lua, 1);
        };

        add(addActorBindings, ObjectTypeName::Actor, { ESM::REC_INTERNAL_PLAYER, ESM::REC_CREA, ESM::REC_NPC_ });
        add(addItemBindings, ObjectTypeName::Item,
            { ESM::REC_ARMO, ESM::REC_BOOK, ESM::REC_CLOT, ESM::REC_INGR, ESM::REC_LIGH, ESM::REC_MISC, ESM::REC_ALCH,
                ESM::REC_WEAP, ESM::REC_APPA, ESM::REC_LOCK, ESM::REC_PROB, ESM::REC_REPA });
        add(addLockableBindings, ObjectTypeName::Lockable,
            { ESM::REC_CONT, ESM::REC_DOOR, ESM::REC_CONT4, ESM::REC_DOOR4 });

        add(addBodyPartBindings, ObjectTypeName::BodyPart, { ESM::REC_BODY });
        add(addCreatureBindings, ObjectTypeName::Creature, { ESM::REC_CREA }, ObjectTypeName::Actor);
        add(addNpcBindings, ObjectTypeName::NPC, { ESM::REC_INTERNAL_PLAYER, ESM::REC_NPC_ }, ObjectTypeName::Actor);
        add(addPlayerBindings, ObjectTypeName::Player, { ESM::REC_INTERNAL_PLAYER }, ObjectTypeName::NPC);

        add(addLevelledCreatureBindings, ObjectTypeName::LevelledCreature, { ESM::REC_LEVC });

        add(addArmorBindings, ObjectTypeName::Armor, { ESM::REC_ARMO }, ObjectTypeName::Item);
        add(addClothingBindings, ObjectTypeName::Clothing, { ESM::REC_CLOT }, ObjectTypeName::Item);
        add(addIngredientBindings, ObjectTypeName::Ingredient, { ESM::REC_INGR }, ObjectTypeName::Item);
        add(addLightBindings, ObjectTypeName::Light, { ESM::REC_LIGH }, ObjectTypeName::Item);
        add(addMiscellaneousBindings, ObjectTypeName::MiscItem, { ESM::REC_MISC }, ObjectTypeName::Item);
        add(addPotionBindings, ObjectTypeName::Potion, { ESM::REC_ALCH }, ObjectTypeName::Item);
        add(addWeaponBindings, ObjectTypeName::Weapon, { ESM::REC_WEAP }, ObjectTypeName::Item);
        add(addBookBindings, ObjectTypeName::Book, { ESM::REC_BOOK }, ObjectTypeName::Item);
        add(addLockpickBindings, ObjectTypeName::Lockpick, { ESM::REC_LOCK }, ObjectTypeName::Item);
        add(addProbeBindings, ObjectTypeName::Probe, { ESM::REC_PROB }, ObjectTypeName::Item);
        add(addApparatusBindings, ObjectTypeName::Apparatus, { ESM::REC_APPA }, ObjectTypeName::Item);
        add(addRepairBindings, ObjectTypeName::Repair, { ESM::REC_REPA }, ObjectTypeName::Item);

        add(addActivatorBindings, ObjectTypeName::Activator, { ESM::REC_ACTI });
        add(addContainerBindings, ObjectTypeName::Container, { ESM::REC_CONT }, ObjectTypeName::Lockable);
        add(addDoorBindings, ObjectTypeName::Door, { ESM::REC_DOOR }, ObjectTypeName::Lockable);
        add(addStaticBindings, ObjectTypeName::Static, { ESM::REC_STAT });

        addEmpty(ObjectTypeName::ESM4Activator, { ESM::REC_ACTI4 });
        addEmpty(ObjectTypeName::ESM4Ammunition, { ESM::REC_AMMO4 });
        addEmpty(ObjectTypeName::ESM4Armor, { ESM::REC_ARMO4 });
        addEmpty(ObjectTypeName::ESM4Book, { ESM::REC_BOOK4 });
        addEmpty(ObjectTypeName::ESM4Clothing, { ESM::REC_CLOT4 });
        addEmpty(ObjectTypeName::ESM4Container, { ESM::REC_CONT4 });
        add(addESM4DoorBindings, ObjectTypeName::ESM4Door, { ESM::REC_DOOR4 }, ObjectTypeName::Lockable);
        addEmpty(ObjectTypeName::ESM4Flora, { ESM::REC_FLOR4 });
        addEmpty(ObjectTypeName::ESM4Furniture, { ESM::REC_FURN4 });
        addEmpty(ObjectTypeName::ESM4Ingredient, { ESM::REC_INGR4 });
        addEmpty(ObjectTypeName::ESM4ItemMod, { ESM::REC_IMOD4 });
        addEmpty(ObjectTypeName::ESM4Light, { ESM::REC_LIGH4 });
        addEmpty(ObjectTypeName::ESM4MiscItem, { ESM::REC_MISC4 });
        addEmpty(ObjectTypeName::ESM4MovableStatic, { ESM::REC_MSTT4 });
        addEmpty(ObjectTypeName::ESM4Potion, { ESM::REC_ALCH4 });
        addEmpty(ObjectTypeName::ESM4Static, { ESM::REC_STAT4 });
        addEmpty(ObjectTypeName::ESM4StaticCollection, { ESM::REC_SCOL4 });
        add(addESM4TerminalBindings, ObjectTypeName::ESM4Terminal, { ESM::REC_TERM4 });
        addEmpty(ObjectTypeName::ESM4Tree, { ESM::REC_TREE4 });
        addEmpty(ObjectTypeName::ESM4Weapon, { ESM::REC_WEAP4 });

        pushTypeToPackageTable(lua);
        const int typeToPackage = lua_gettop(lua);
        pushPackageToTypeTable(lua);
        const int packageToType = lua_gettop(lua);
        for (const auto& [type, name] : luaObjectTypeInfo)
        {
            LuaUtil::Binding::pushString(lua, name);
            lua_rawget(lua, types);
            if (!lua_isnil(lua, -1))
            {
                lua_pushnumber(lua, type);
                lua_pushvalue(lua, -2);
                lua_rawset(lua, typeToPackage);
                lua_pushvalue(lua, -1);
                lua_pushnumber(lua, type);
                lua_rawset(lua, packageToType);
            }
            lua_pop(lua, 1);
        }
        lua_pop(lua, 2);
        LuaUtil::wrapReadOnly(lua);
        lua_pushvalue(lua, -1);
        lua_setfield(lua, LUA_REGISTRYINDEX, packageKey);
    }
}
