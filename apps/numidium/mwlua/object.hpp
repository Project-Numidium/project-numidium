#ifndef MWLUA_OBJECT_H
#define MWLUA_OBJECT_H

#include <stdexcept>

#include <components/lua/binding.hpp>

#include <components/esm3/cellref.hpp>

#include "../mwworld/ptr.hpp"

namespace MWLua
{
    struct SelfObject;

    // ObjectId is a unique identifier of a game object.
    // It can change only if the order of content files was change.
    using ObjectId = ESM::RefNum;
    inline ObjectId getId(const MWWorld::Ptr& ptr)
    {
        return ptr.getCellRef().getRefNum();
    }

    // Lua scripts can't use MWWorld::Ptr directly, because lifetime of a script can be longer than lifetime of Ptr.
    // `GObject` and `LObject` are intended to be passed to Lua as a userdata.
    // It automatically updates the underlying Ptr when needed.
    class Object : public MWWorld::SafePtr
    {
    public:
        using SafePtr::SafePtr;
        const MWWorld::Ptr& ptr() const
        {
            const MWWorld::Ptr& res = ptrOrEmpty();
            if (res.isEmpty())
                throw std::runtime_error("Object is not available: " + id().toString());
            return res;
        }

        virtual bool isLObject() const { return false; }
        virtual bool isGObject() const { return false; }
        virtual bool isSelfObject() const { return false; }
    };

    // Used only in local scripts
    struct LCell
    {
        MWWorld::CellStore* mStore;
    };
    class LObject : public Object
    {
        using Object::Object;

        bool isLObject() const override { return true; }
    };

    // Used only in global scripts
    struct GCell
    {
        MWWorld::CellStore* mStore;
    };
    class GObject : public Object
    {
        using Object::Object;

        bool isGObject() const override { return true; }
    };

    inline constexpr char localObjectType[] = "Numidium.LObject";
    inline constexpr char globalObjectType[] = "Numidium.GObject";
    inline constexpr char selfObjectType[] = "Numidium.SelfObject";
    inline constexpr char localCellType[] = "Numidium.LCell";
    inline constexpr char globalCellType[] = "Numidium.GCell";

    Object* readGameObject(lua_State* lua, int index);
    LCell* readLocalCell(lua_State* lua, int index);
    GCell* readGlobalCell(lua_State* lua, int index);

    template <class T>
    T* readObjectOrCell(lua_State* lua, int index)
    {
        if constexpr (std::is_same_v<T, LCell>)
            return readLocalCell(lua, index);
        else if constexpr (std::is_same_v<T, GCell>)
            return readGlobalCell(lua, index);
        else
            return dynamic_cast<T*>(readGameObject(lua, index));
    }

    template <class T>
    T& checkObjectOrCell(lua_State* lua, int index)
    {
        if (auto* value = readObjectOrCell<T>(lua, index))
            return *value;
        throw std::runtime_error(std::is_same_v<T, LCell> || std::is_same_v<T, GCell>
                ? "Expected a cell for this script context"
                : "Expected a game object for this script context");
    }

    using ObjectIdList = std::shared_ptr<std::vector<ObjectId>>;
    template <typename Obj>
    struct ObjectList
    {
        ObjectIdList mIds;
    };
    using GObjectList = ObjectList<GObject>;
    using LObjectList = ObjectList<LObject>;

    template <class Obj>
    void pushObjectList(lua_State* lua, ObjectList<Obj> list);

    template <class Obj>
    const ObjectList<Obj>* readObjectList(lua_State* lua, int index);

    template <typename Obj>
    struct Inventory
    {
        Obj mObj;
    };

    template <class Obj>
    void pushInventory(lua_State* lua, Inventory<Obj> inventory);

    template <typename Obj>
    struct Owner
    {
        Obj mObj;
    };

    // Reuse userdata across equivalent pushes.
    int pushCachedObject(lua_State* state, const LObject& value);
    int pushCachedObject(lua_State* state, const GObject& value);
    int pushCachedObject(lua_State* state, const LCell& value);
    int pushCachedObject(lua_State* state, const GCell& value);

    inline void pushEngineArgument(lua_State* lua, const LObject& value)
    {
        pushCachedObject(lua, value);
    }
    inline void pushEngineArgument(lua_State* lua, const GObject& value)
    {
        pushCachedObject(lua, value);
    }
    inline void pushEngineArgument(lua_State* lua, const GCell& value)
    {
        pushCachedObject(lua, value);
    }

    // Forget world-bound cache entries.
    void clearObjectCaches(lua_State* state);
}

#endif // MWLUA_OBJECT_H
