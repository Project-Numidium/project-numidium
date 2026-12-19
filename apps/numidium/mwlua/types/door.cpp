#include "nativerecord.hpp"
#include "types.hpp"

#include "../nativefunction.hpp"

#include <components/esm3/loaddoor.hpp>
#include <components/esm4/loaddoor.hpp>
#include <components/lua/util.hpp>
#include <components/lua/utilpackage.hpp>
#include <components/misc/convert.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/resource/resourcesystem.hpp>

#include "apps/numidium/mwworld/class.hpp"
#include "apps/numidium/mwworld/worldmodel.hpp"

namespace MWLua
{
    namespace
    {
        template <bool Writable>
        void addUserType(lua_State* lua)
        {
            Types::RecordFields<ESM::Door, Writable> record(lua, "ESM3_Door");
            record.idProperty(false);
            record.template field<&ESM::Door::mName>("name");
            record.model();
            record.template field<&ESM::Door::mScript>("mwscript");
            record.template field<&ESM::Door::mOpenSound>("openSound");
            record.template field<&ESM::Door::mCloseSound>("closeSound");
            record.finish();
        }
    }

    ESM::Door tableToDoor(lua_State* lua, int index)
    {
        const Types::DraftTable rec(lua, index);
        auto door = rec.fromTemplate<ESM::Door>();
        rec.assign("name", door.mName);
        rec.model(door.mModel);
        rec.assign("mwscript", door.mScript);
        rec.assign("openSound", door.mOpenSound);
        rec.assign("closeSound", door.mCloseSound);
        return door;
    }

    static const MWWorld::Ptr& doorPtr(const Object& o)
    {
        return verifyType(ESM::REC_DOOR, o.ptr());
    }

    static const MWWorld::Ptr& door4Ptr(const Object& o)
    {
        return verifyType(ESM::REC_DOOR4, o.ptr());
    }

    void addMutableDoorType(lua_State* lua)
    {
        addUserType<true>(lua);
    }

    void addDoorBindings(lua_State* lua, const Context&)
    {
        Native::constants<MWWorld::DoorState>(lua, "STATE",
            {
                { "Idle", MWWorld::DoorState::Idle },
                { "Opening", MWWorld::DoorState::Opening },
                { "Closing", MWWorld::DoorState::Closing },
            });
        Types::addDraftFunction<tableToDoor>(lua);
        Native::bind(lua, "getDoorState", [](const Object& o) -> MWWorld::DoorState {
            const MWWorld::Ptr& ptr = doorPtr(o);
            return ptr.getClass().getDoorState(ptr);
        });
        Native::bind(lua, "isOpen", [](const Object& o) {
            const MWWorld::Ptr& ptr = doorPtr(o);
            bool doorIsIdle = ptr.getClass().getDoorState(ptr) == MWWorld::DoorState::Idle;
            bool doorIsOpen = ptr.getRefData().getPosition().rot[2] != ptr.getCellRef().getPosition().rot[2];

            return doorIsIdle && doorIsOpen;
        });
        Native::bind(lua, "isClosed", [](const Object& o) {
            const MWWorld::Ptr& ptr = doorPtr(o);
            bool doorIsIdle = ptr.getClass().getDoorState(ptr) == MWWorld::DoorState::Idle;
            bool doorIsOpen = ptr.getRefData().getPosition().rot[2] != ptr.getCellRef().getPosition().rot[2];

            return doorIsIdle && !doorIsOpen;
        });
        Native::bind(lua, "activateDoor", [](const Object& o, std::optional<bool> openState) {
            bool allowChanges = o.isGObject() || o.isSelfObject();
            if (!allowChanges)
                throw std::runtime_error("Can only be used in global scripts or in local scripts on self.");

            const MWWorld::Ptr& ptr = doorPtr(o);
            auto world = MWBase::Environment::get().getWorld();

            if (!openState.has_value())
                world->activateDoor(ptr);
            else if (*openState)
                world->activateDoor(ptr, MWWorld::DoorState::Opening);
            else
                world->activateDoor(ptr, MWWorld::DoorState::Closing);
        });
        Native::bind(lua, "isTeleport", [](const Object& o) { return doorPtr(o).getCellRef().getTeleport(); });
        Native::bind(lua, "destPosition", [](const Object& o) -> glm::vec3 {
            return Misc::Convert::toGlm(doorPtr(o).getCellRef().getDoorDest().asVec3());
        });
        Native::bind(lua, "destRotation", [](const Object& o) -> LuaUtil::TransformQ {
            return { Misc::Convert::makeGlmQuat(doorPtr(o).getCellRef().getDoorDest().rot) };
        });
        Native::bind(lua, "destCell", [](const Object& o) -> std::optional<std::variant<GCell, LCell>> {
            const MWWorld::CellRef& cellRef = doorPtr(o).getCellRef();
            if (!cellRef.getTeleport())
                return std::nullopt;
            MWWorld::CellStore* cell = MWBase::Environment::get().getWorldModel()->findCell(cellRef.getDestCell());
            if (cell == nullptr)
                return std::nullopt;
            if (o.isGObject())
                return GCell{ cell };
            else
                return LCell{ cell };
        });

        addRecordFunctionBinding<ESM::Door>(lua);

        addUserType<false>(lua);
    }

    void addESM4DoorBindings(lua_State* lua, const Context&)
    {
        Native::bind(lua, "isTeleport", [](const Object& o) { return door4Ptr(o).getCellRef().getTeleport(); });
        Native::bind(lua, "destPosition", [](const Object& o) -> glm::vec3 {
            return Misc::Convert::toGlm(door4Ptr(o).getCellRef().getDoorDest().asVec3());
        });
        Native::bind(lua, "destRotation", [](const Object& o) -> LuaUtil::TransformQ {
            return { Misc::Convert::makeGlmQuat(door4Ptr(o).getCellRef().getDoorDest().rot) };
        });
        Native::bind(lua, "destCell", [](const Object& o) -> std::optional<std::variant<GCell, LCell>> {
            const MWWorld::CellRef& cellRef = door4Ptr(o).getCellRef();
            if (!cellRef.getTeleport())
                return std::nullopt;
            MWWorld::CellStore* cell = MWBase::Environment::get().getWorldModel()->findCell(cellRef.getDestCell());
            if (cell == nullptr)
                return std::nullopt;
            if (o.isGObject())
                return GCell{ cell };
            else
                return LCell{ cell };
        });

        addRecordFunctionBinding<ESM4::Door>(lua, "ESM4Door");

        Types::RecordFields<ESM4::Door, false> record(lua, "ESM4_Door");
        record.idProperty(true);
        record.field<&ESM4::Door::mFullName>("name");
        record.model();
        record.flag<ESM4::Door::Flag_AutomaticDoor, &ESM4::Door::mDoorFlags>("isAutomatic");
        record.property<[](const ESM4::Door& value) { return ESM::RefId(value.mOpenSound).serializeText(); }>(
            "openSound");
        record.property<[](const ESM4::Door& value) { return ESM::RefId(value.mCloseSound).serializeText(); }>(
            "closeSound");
        record.finish();
    }
}
