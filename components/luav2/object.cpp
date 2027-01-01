#include "actorstats.hpp"
#include "sessionrules.hpp"
#include "movement.hpp"
#include "physicsservice.hpp"
#include "datatypes/math.hpp"
#include "replicationservice.hpp"
#include "worldbindings.hpp"
#include "recordservice.hpp"

#include <algorithm>
#include <cmath>

namespace LuaV2
{
    using namespace LuaUtil::Binding;
    namespace
    {
        constexpr char type[] = "Numidium.Object";
        struct Object
        {
            WorldBindings* mView;
            ObjectPtr mNode;
        };

        constexpr char actorType[] = "Numidium.MorrowindActor";
        int actorProperty(lua_State* lua);
        int index(lua_State* lua);
        int assign(lua_State* lua);
        int checkClass(lua_State* lua);
        int getChildren(lua_State* lua);
        int getBoundingBox(lua_State* lua);
        int getRenderInfo(lua_State* lua);
        int getAttribute(lua_State* lua);
        int setAttribute(lua_State* lua);
        int propertyChanged(lua_State* lua);
        int attributeChanged(lua_State* lua);
    }

    ObjectPtr checkObject(lua_State* lua, int index, WorldBindings& view)
    {
        auto* object = static_cast<Object*>(testUserdata(lua, index, type));
        if (!object || object->mView != &view || !object->mNode->mValid)
            throw std::runtime_error("Expected a live object in this world");
        return object->mNode;
    }

    void registerObject(lua_State* lua)
    {
        registerActorStats(lua);
        if (luaL_newmetatable(lua, actorType))
        {
            setFunction<actorProperty>(lua, "__index");
            lua_pushboolean(lua, false);
            lua_setfield(lua, -2, "__metatable");
            lua_setreadonly(lua, -1, true);
        }
        lua_pop(lua, 1);
        if (!luaL_newmetatable(lua, type))
        {
            lua_pop(lua, 1);
            return;
        }
        setFunction<index>(lua, "__index");
        setFunction<assign>(lua, "__newindex");
        lua_pushboolean(lua, false);
        lua_setfield(lua, -2, "__metatable");
        lua_setreadonly(lua, -1, true);
        lua_pop(lua, 1);
    }

    void WorldBindings::push(lua_State* lua, const ObjectPtr& object)
    {
        if (!object)
        {
            lua_pushnil(lua);
            return;
        }
        if (object->mState.mKind == Kind::Record && !object->mDefinition && mWorld->mRecords)
        {
            const auto canonical = mWorld->record(object->mState.mId);
            if (canonical && canonical != object)
                return push(lua, canonical);
        }
        auto& ref = mHandles[object.get()].mValue;
        if (ref)
            ref.push(lua);
        else
        {
            pushUserdata(lua, type, Object{ this, object });
            ref = RegistryRef(lua, -1);
        }
    }

    void WorldBindings::pushGameProperty(lua_State* lua, const ObjectPtr& node, std::string_view key)
    {
        auto& ref = mHandles.at(node.get()).mGameView;
        if (!ref)
        {
            mObjectFactory.push(lua);
            push(lua, node);
            call(lua, 1, 1);
            ref = RegistryRef(lua, -1);
        }
        else
            ref.push(lua);
        pushString(lua, key);
        lua_gettable(lua, -2);
        lua_remove(lua, -2);
    }

    void WorldBindings::pushMorrowindActor(lua_State* lua, const ObjectPtr& actor)
    {
        auto& ref = mHandles.at(actor.get()).mMorrowind;
        if (ref)
            ref.push(lua);
        else
        {
            pushUserdata(lua, actorType, Object{ this, actor });
            ref = RegistryRef(lua, -1);
        }
    }

    namespace
    {
        const Value* findAttribute(const Node& node, std::string_view key)
        {
            for (const auto* fields : { &node.mPrivate, &node.mState.mAttributes })
                if (const auto it = fields->find(key); it != fields->end())
                    return &it->second;
            return nullptr;
        }

        void pushAttribute(lua_State* lua, const Value& value)
        {
            if (const auto* number = std::get_if<double>(&value))
                lua_pushnumber(lua, *number);
            else if (const auto* flag = std::get_if<bool>(&value))
                lua_pushboolean(lua, *flag);
            else
                pushString(lua, std::get<std::string>(value));
        }

        void pushFields(lua_State* lua, const std::map<std::string, Attributes>& groups, const char* name)
        {
            lua_newtable(lua);
            if (const auto group = groups.find(name); group != groups.end())
            {
                for (const auto& [key, field] : group->second)
                {
                    pushAttribute(lua, field);
                    lua_setfield(lua, -2, key.c_str());
                }
            }
            lua_setreadonly(lua, -1, true);
        }

        void pushReference(lua_State* lua, const Node& node)
        {
            lua_newtable(lua);
            const auto& data = node.mState.mViewerData;
            const auto* rank = findAttribute(node, "OwnerRank");
            if (rank && std::holds_alternative<double>(*rank))
            {
                pushAttribute(lua, *rank);
                lua_setfield(lua, -2, "OwnerRank");
            }
            const auto* global = findAttribute(node, "OwnerGlobal");
            if (global && std::holds_alternative<std::string>(*global))
            {
                pushAttribute(lua, *global);
                lua_setfield(lua, -2, "OwnerGlobal");
                const auto group = data.find("Globals");
                const auto& name = std::get<std::string>(*global);
                if (group != data.end() && group->second.contains(name))
                {
                    pushAttribute(lua, group->second.at(name));
                    lua_setfield(lua, -2, "OwnerGlobalValue");
                }
            }
            pushFields(lua, data, "Stolen");
            lua_setfield(lua, -2, "StolenFrom");
            lua_setreadonly(lua, -1, true);
        }

        void pushCustomClass(lua_State* lua, const std::map<std::string, Attributes>& groups, const std::string& name)
        {
            const auto it = groups.find("MWClass");
            if (it == groups.end() || !it->second.contains("Custom"))
            {
                lua_pushnil(lua);
                return;
            }
            const auto& fields = it->second;
            lua_newtable(lua);
            pushString(lua, name);
            lua_setfield(lua, -2, "Name");
            pushAttribute(lua, fields.at("Description"));
            lua_setfield(lua, -2, "Description");
            static constexpr const char* specializations[]{ "Combat", "Magic", "Stealth" };
            const auto spec = std::get<double>(fields.at("Specialization"));
            pushString(lua, specializations[static_cast<int>(std::clamp(spec, 0., 2.))]);
            lua_setfield(lua, -2, "Specialization");
            const auto list = [&](const char* field, std::string prefix, int count) {
                lua_createtable(lua, count, 0);
                for (int i = 0; i < count; ++i)
                {
                    pushAttribute(lua, fields.at(prefix + std::to_string(i)));
                    lua_rawseti(lua, -2, i + 1);
                }
                lua_setreadonly(lua, -1, true);
                lua_setfield(lua, -2, field);
            };
            list("FavoriteAttributes", "Attribute", 2);
            list("MajorSkills", "Major", 5);
            list("MinorSkills", "Minor", 5);
            lua_setreadonly(lua, -1, true);
        }

        int actorProperty(lua_State* lua)
        {
            const auto& [view, actor] = *static_cast<Object*>(luaL_checkudata(lua, 1, actorType));
            if (!actor->mValid || !actor->mState.mMorrowind)
                throw std::runtime_error("Actor is no longer available");
            const auto& data = *actor->mState.mMorrowind;
            const auto key = checkString(lua, 2);
            if (key == "Stats")
                view->pushStat(lua, actor, "Stats");
            else if (key == "BirthSignId" || key == "Bounty")
            {
                const auto it = actor->mState.mAttributes.find(key == "Bounty" ? "Bounty" : "BirthSign");
                if (it != actor->mState.mAttributes.end())
                    pushAttribute(lua, it->second);
                else
                    lua_pushnil(lua);
            }
            else if (key == "FactionRanks" || key == "Expelled" || key == "CustomClass"
                || key == "ActiveEffects" || key == "PowerUses" || key == "SkillIncreases" || key == "Reputation")
            {
                const auto player = view->world().find(view->mLocalPlayer);
                if (!view->world().authority() && (!player || player->mState.mActor != actor->mState.mId))
                {
                    lua_pushnil(lua);
                    return 1;
                }
                const auto& groups = view->world().authority() ? actor->mMechanics : player->mState.mViewerData;
                if (key == "ActiveEffects")
                {
                    lua_newtable(lua);
                    int index = 0;
                    for (const auto& [group, values] : groups)
                        if (group.starts_with("Effect"))
                        {
                            pushFields(lua, groups, group.c_str());
                            lua_rawseti(lua, -2, ++index);
                        }
                }
                else if (key == "CustomClass")
                    pushCustomClass(lua, groups, data.mClass);
                else if (key == "Reputation")
                {
                    const auto group = groups.find("Reputation");
                    if (group != groups.end() && group->second.contains("Value"))
                        pushAttribute(lua, group->second.at("Value"));
                    else
                        lua_pushnumber(lua, 0);
                }
                else
                    pushFields(lua, groups, std::string(key).c_str());
            }
            else if (key == "FactionId" && !data.mFaction.empty())
                pushString(lua, data.mFaction);
            else if (key == "FactionRank" && !data.mFaction.empty())
                lua_pushnumber(lua, data.mFactionRank);
            else if (key == "ClassId" && !data.mClass.empty())
                pushString(lua, data.mClass);
            else if (key == "RaceId" && !data.mRace.empty())
                pushString(lua, data.mRace);
            else if (key == "BaseDisposition")
                lua_pushnumber(lua, data.mBaseDisposition);
            else if (key == "ServiceFlags")
                lua_pushnumber(lua, data.mServices);
            else if (key == "OffersTravel")
                lua_pushboolean(lua, data.mOffersTravel);
            else
                lua_pushnil(lua);
            return 1;
        }

        Object& self(lua_State* lua, bool requireLive = true)
        {
            auto* object = static_cast<Object*>(testUserdata(lua, 1, type));
            if (!object || (requireLive && !object->mNode->mValid))
                throw std::runtime_error("Expected a live world object");
            return *object;
        }

        int raycastInteraction(lua_State* lua)
        {
            const auto& [view, node] = self(lua);
            const auto& ray = view->world().mInteractionRay;
            const auto query = readRay(lua);
            if (!ray || !isA(node->mState.mKind, "Actor"))
                return pushRaycastResult(lua, query, {}, view);
            return pushRaycastResult(lua, query, ray(node, query.mFrom, query.mTo), view);
        }

        int getEquipped(lua_State* lua)
        {
            const auto& [view, node] = self(lua);
            view->push(lua, view->world().equipped(node->mState.mParent, checkString(lua, 2)));
            return 1;
        }

        int getEquippedRecords(lua_State* lua)
        {
            const auto& [view, node] = self(lua);
            lua_newtable(lua);
            for (const auto& [slot, id] : node->mState.mSlots)
            {
                view->push(lua, view->world().record(id));
                lua_setfield(lua, -2, slot.c_str());
            }
            return 1;
        }

        int getSlotRecord(lua_State* lua)
        {
            const auto& [view, node] = self(lua);
            const auto& slots = node->mState.mSlots;
            const auto it = slots.find(std::string(checkString(lua, 2)));
            view->push(lua, it == slots.end() ? nullptr : view->world().record(it->second));
            return 1;
        }

        bool stackProperty(lua_State* lua, const ItemStack& item, std::string_view key)
        {
            if (key == "EquippedSlot" && !item.mSlot.empty())
                pushString(lua, item.mSlot);
            else if (key == "Count")
                lua_pushnumber(lua, item.mCount);
            else if (key == "Weight")
                lua_pushnumber(lua, item.mWeight);
            else if (key == "Condition")
                lua_pushinteger(lua, item.mLegacy.mCondition);
            else if (key == "Charge")
                lua_pushnumber(lua, item.mLegacy.mCharge);
            else if (key == "Soul")
                pushString(lua, item.mLegacy.mSoul);
            else if (key == "Owner")
                pushString(lua, item.mLegacy.mOwner);
            else if (key == "Faction")
                pushString(lua, item.mLegacy.mFaction);
            else if (key == "Script")
                pushString(lua, item.mLegacy.mScript);
            else
                return false;
            return true;
        }

        // Game specializations retain the ordinary kind chain (e.g. NPC and Actor).
        // Do not change serialized Kind values or legacy ClassName comparisons.
        bool gameClass(World& world, const ObjectState& state, std::string_view name)
        {
            const auto* rules = sessionRules(world.mRecords);
            const std::string_view prefix = rules ? std::string_view(rules->mObjectNamespace) : "Morrowind";
            if (prefix.empty() || !name.starts_with(prefix))
                return false;
            name.remove_prefix(prefix.size());
            if (!isA(state.mKind, name))
                return false;
            if (name == "Actor" || name == "NPC" || name == "Creature")
                return rules || state.mMorrowind.has_value();
            return name == "Door" || name == "Container" || name == "Activator" || name == "Item"
                || name == "Weapon" || name == "Armor" || name == "Clothing" || name == "Equipment";
        }

        int index(lua_State* lua)
        {
            const auto& [view, node] = self(lua, false);
            const auto& state = node->mState;
            const auto key = checkString(lua, 2);
            if (key == "Id")
                pushString(lua, state.mId);
            else if (key == "IsValid")
                lua_pushboolean(lua, node->mValid);
            else if (key == "ClassName")
                pushString(lua, node->mDefinition ? node->mDefinition->mType->mClass : className(state.mKind));
            else if (key == "IsA")
                pushFunction<checkClass>(lua);
            else if (!node->mValid)
                throw std::runtime_error("World object is no longer valid");
            else if (key == "Name")
                pushString(lua, state.mName);
            else if (key == "Parent")
                view->push(lua, view->world().find(state.mParent));
            else if (key == "GetChildren")
                pushFunction<getChildren>(lua);
            else if (key == "GetAttribute")
                pushFunction<getAttribute>(lua);
            else if (key == "SetAttribute")
                pushFunction<setAttribute>(lua);
            else if (key == "Changed")
                view->signal(node, false, "Changed").push(lua);
            else if (key == "GetPropertyChangedSignal")
                pushFunction<propertyChanged>(lua);
            else if (key == "GetAttributeChangedSignal")
                pushFunction<attributeChanged>(lua);
            else if (key == "Character" && state.mKind == Kind::Player)
                view->push(lua, view->world().find(state.mCharacter));
            else if (key == "Actor" && state.mKind == Kind::Player)
                view->push(lua, view->world().find(state.mActor));
            else if (key == "Revision")
                lua_pushnumber(lua, state.mRevision);
            else if (key == "Inventory" && (isA(state.mKind, "Actor") || state.mKind == Kind::Container))
                view->push(lua, view->world().find("inventory:" + state.mId));
            else if (key == "Animator" && view->mPushAnimator && isA(state.mKind, "Actor"))
                view->mPushAnimator(lua, node);
            else if (key == "Morrowind" && state.mKind == Kind::Record
                && (state.mAttributes.contains("OpenSoundId") || (node->mDefinition && node->mDefinition->mType->isA("DoorRecord"))))
            {
                lua_createtable(lua, 0, 2);
                for (const auto* field : { "OpenSoundId", "CloseSoundId" })
                {
                    const auto& sounds = node->mDefinition ? node->mDefinition->mFields : state.mAttributes;
                    const auto it = sounds.find(field);
                    if (it == sounds.end())
                        continue;
                    const auto* id = std::get_if<std::string>(&it->second);
                    if (id && !id->empty())
                    {
                        pushString(lua, *id);
                        lua_setfield(lua, -2, field);
                    }
                }
                lua_setreadonly(lua, -1, true);
            }
            else if (key == "Morrowind" && state.mMorrowind)
                view->pushMorrowindActor(lua, node);
            else if (key == "RaycastInteraction" && isA(state.mKind, "Actor"))
                pushFunction<raycastInteraction>(lua);
            else if (key == "IsGrounded" && isA(state.mKind, "Actor"))
                lua_pushboolean(lua, state.mGrounded);
            else if (key == "IsFlying" && isA(state.mKind, "Actor") && view->world().authority())
                lua_pushboolean(lua, node->mFlying);
            else if (key == "IsSwimming" && isA(state.mKind, "Actor"))
            {
                const auto level = swimLevel(view->world(), state, state.mBounds.mHeight);
                lua_pushboolean(lua, level && state.mPosition.mZ < *level);
            }
            else if (key == "IsUnderwater" && isA(state.mKind, "Actor"))
            {
                const auto cell = view->world().find(state.mParent);
                const auto* water = cell ? findAttribute(*cell, "WaterLevel") : nullptr;
                const auto* height = water ? std::get_if<double>(water) : nullptr;
                lua_pushboolean(lua, height && state.mPosition.mZ < *height);
            }
            else if (key == "CollisionHeight" && isA(state.mKind, "Actor"))
                lua_pushnumber(lua, state.mBounds.mHeight);
            else if (key == "CollisionHalfDepth" && isA(state.mKind, "Actor"))
                lua_pushnumber(lua, state.mBounds.mHalfDepth);
            else if (key == "CollisionRadius" && isA(state.mKind, "Actor"))
                lua_pushnumber(lua, state.mBounds.mRadius);
            else if (key == "Encumbrance" && isA(state.mKind, "Actor"))
            {
                const auto bag = view->world().find("inventory:" + state.mId);
                if (bag && bag->mState.mEncumbrance >= 0)
                    lua_pushnumber(lua, bag->mState.mEncumbrance);
                else
                    lua_pushnil(lua);
            }
            else if (key == "Equipment" && isA(state.mKind, "Actor"))
                view->push(lua, view->world().find("equipment:" + state.mId));
            else if (key == "GetItems" && state.mKind == Kind::Inventory)
                pushFunction<getChildren>(lua);
            else if (key == "TotalWeight" && state.mKind == Kind::Inventory)
                lua_pushnumber(lua, view->world().totalWeight(state.mId));
            else if (key == "Capacity" && state.mKind == Kind::Inventory)
                lua_pushnumber(lua, state.mCapacity);
            else if (key == "IsResolved" && state.mKind == Kind::Inventory)
                lua_pushboolean(lua, state.mResolved);
            else if ((key == "ItemAdded" || key == "ItemRemoved") && state.mKind == Kind::Inventory)
                view->signal(node, false, key).push(lua);
            else if (key == "GetItem" && state.mKind == Kind::Equipment)
                pushFunction<getEquipped>(lua);
            else if (key == "GetRecord" && state.mKind == Kind::Equipment)
                pushFunction<getSlotRecord>(lua);
            else if (key == "GetRecords" && state.mKind == Kind::Equipment)
                pushFunction<getEquippedRecords>(lua);
            else if (key == "Physics" && state.mKind == Kind::Cell)
            {
                auto& casts = view->world().mCellCasts;
                if (const auto it = casts.find(state.mId); it != casts.end())
                    pushPhysicsService(lua, it->second, view, nullptr, state.mId);
                else if (view->world().authority() && !view->world().mCast)
                    pushPhysicsService(lua, view->world().mCast, view, nullptr, state.mId);
                else
                    lua_pushnil(lua);
            }
            else if (key == "Model" && state.mKind == Kind::Record)
                pushString(lua, state.mModel);
            else if (key == "RecordId" && state.mKind == Kind::Record)
                pushString(lua, node->mDefinition && state.mRecord.empty() ? std::string_view(node->mDefinition->mId)
                                                                              : std::string_view(state.mId).substr(7));
            else if (key == "IsDynamic" && state.mKind == Kind::Record)
                lua_pushboolean(lua, state.mRecordData != nullptr);
            else if (key == "Origin" && state.mKind == Kind::Record)
                pushString(lua, !state.mRecordData ? "Content" : state.mRecordData->mGenerated ? "Generated" : "Runtime");
            else if (key == "Enchantment" && node->mDefinition && node->mDefinition->mFields.contains("EnchantmentId"))
            {
                const auto& id = std::get<std::string>(node->mDefinition->mFields.at("EnchantmentId"));
                view->push(lua, view->world().record("record:" + id, "Enchantments"));
            }
            else if (state.mKind == Kind::Record && state.mAttributes.contains(key))
                return getAttribute(lua);
            else if (node->mDefinition)
            {
                if (!RecordService::pushField(lua, *node->mDefinition, key))
                    lua_pushnil(lua);
            }
            else if (key == "Record" && isA(state.mKind, "WorldObject"))
                view->push(lua, view->world().record(state.mRecord));
            else if (key == "GetBoundingBox" && isA(state.mKind, "WorldObject"))
                pushFunction<getBoundingBox>(lua);
            else if (key == "GetRenderInfo" && isA(state.mKind, "WorldObject"))
                pushFunction<getRenderInfo>(lua);
            else if (key == "Position" && isA(state.mKind, "WorldObject"))
                Math::push(lua, Math::vector3(state.mPosition));
            else if (key == "Rotation" && isA(state.mKind, "WorldObject"))
                Math::push(lua, Math::fromEulerAngles(Math::vector3(state.mRotation)));
            else if (key == "Transform" && isA(state.mKind, "WorldObject"))
                Math::push(lua, Math::Transform{ Math::vector3(state.mPosition),
                                    Math::fromEulerAngles(Math::vector3(state.mRotation)) });
            else if (key == "Morrowind" && !sessionRules(view->world().mRecords)
                && (state.mStack || state.mKind == Kind::Container || state.mKind == Kind::Door
                    || state.mKind == Kind::Activator))
                pushReference(lua, *node);
            else if ((state.mKind == Kind::Container || state.mKind == Kind::Door || state.mKind == Kind::Activator)
                && (key == "Owner" || key == "Faction" || key == "DestinationCellId" || key == "Locked"
                    || key == "LockLevel" || key == "Trapped" || key == "Teleport"))
            {
                const auto* value = findAttribute(*node, key);
                if (key == "LockLevel")
                    lua_pushnumber(lua, value && std::holds_alternative<double>(*value) ? std::get<double>(*value) : 0.);
                else if (key == "Locked" || key == "Trapped" || key == "Teleport")
                    lua_pushboolean(lua, value && *value == Value(true));
                else if (value && std::holds_alternative<std::string>(*value))
                    pushString(lua, std::get<std::string>(*value));
                else if (key == "DestinationCellId")
                    lua_pushnil(lua);
                else
                    lua_pushstring(lua, "");
            }
            else if (key == "IsOpen" && (state.mKind == Kind::Door || state.mKind == Kind::Activator))
                lua_pushboolean(lua, state.mOpen);
            else if (key == "IsMoving" && (state.mKind == Kind::Door || state.mKind == Kind::Activator))
                lua_pushboolean(lua, state.mMotion.has_value());
            else if (state.mMorrowind && isA(state.mKind, "Actor"))
            {
                view->pushMorrowindActor(lua, node);
                pushString(lua, key);
                lua_gettable(lua, -2);
                lua_remove(lua, -2);
            }
            else if (state.mStack && stackProperty(lua, *state.mStack, key))
                return 1;
            else if (view->mObjectFactory && (isA(state.mKind, "WorldObject") || state.mKind == Kind::Equipment))
                view->pushGameProperty(lua, node, key);
            else
                lua_pushnil(lua);
            return 1;
        }

        int assign(lua_State* lua)
        {
            const auto& [view, node] = self(lua);
            if (checkString(lua, 2) != "IsOpen")
                throw std::runtime_error("Unknown or read-only world property");
            view->world().setOpen(node, checkBoolean(lua, 3));
            return 0;
        }

        int checkClass(lua_State* lua)
        {
            const auto& [view, node] = self(lua, false);
            const auto name = checkString(lua, 2);
            lua_pushboolean(lua, node->mDefinition ? node->mDefinition->mType->isA(name)
                : isA(node->mState.mKind, name) || gameClass(view->world(), node->mState, name));
            return 1;
        }

        int getRenderInfo(lua_State* lua)
        {
            const auto& [view, node] = self(lua);
            return view->mPushRenderInfo ? view->mPushRenderInfo(lua, node->mState) : 0;
        }

        int getBoundingBox(lua_State* lua)
        {
            const auto& [view, node] = self(lua);
            if (view->mPushBounds)
                return view->mPushBounds(lua, node->mState);
            return 0;
        }

        int getChildren(lua_State* lua)
        {
            const auto& [view, node] = self(lua);
            view->pushList(lua, Kind::Object, node->mState.mId);
            return 1;
        }

        int getAttribute(lua_State* lua)
        {
            if (const auto* value = findAttribute(*self(lua).mNode, checkString(lua, 2)))
                pushAttribute(lua, *value);
            else
                lua_pushnil(lua);
            return 1;
        }

        int setAttribute(lua_State* lua)
        {
            const auto& [view, node] = self(lua);
            std::optional<Value> value;
            switch (lua_type(lua, 3))
            {
                case LUA_TNIL:
                    break;
                case LUA_TBOOLEAN:
                    value = checkBoolean(lua, 3);
                    break;
                case LUA_TNUMBER:
                    if (!std::isfinite(checkNumber(lua, 3)))
                        throw std::invalid_argument("Expected a finite number");
                    value = checkNumber(lua, 3);
                    break;
                case LUA_TSTRING:
                    if (checkString(lua, 3).size() > 512)
                        throw std::invalid_argument("Attribute text exceeds 512 bytes");
                    value = std::string(checkString(lua, 3));
                    break;
                default:
                    throw std::invalid_argument("Unsupported attribute value");
            }
            auto& world = view->world();
            const std::string name(checkString(lua, 2));
            if (name.starts_with("ItemProperty:"))
                throw std::invalid_argument("Use ItemService for registered stack properties");
            const auto scope = lua_isnumber(lua, 4) ? readScope(lua, 4)
                : (!lua_isnoneornil(lua, 4) && checkBoolean(lua, 4)) ? ReplicationScope::Default
                                                                   : ReplicationScope::ServerOnly;
            const bool clear = !value;
            world.setAttribute(node, name, std::move(value), scope != ReplicationScope::ServerOnly);
            world.mReplication.setAttributeScope(node, name, clear ? ReplicationScope::Default : scope);
            return 0;
        }

        int propertyChanged(lua_State* lua)
        {
            const auto& [view, node] = self(lua);
            const auto key = checkString(lua, 2);
            // Resolve aliases once, at subscription time. Existing attribute and
            // property listeners share the same signal and replication scope.
            if (view->mObjectFactory && isA(node->mState.mKind, "WorldObject"))
            {
                view->mObjectFactory.push(lua);
                lua_pushvalue(lua, 1);
                lua_pushvalue(lua, 2);
                call(lua, 2, 1);
                if (lua_type(lua, -1) == LUA_TSTRING)
                {
                    view->signal(node, true, checkString(lua, -1)).push(lua);
                    return 1;
                }
                lua_pop(lua, 1);
            }
            view->signal(node, false, key).push(lua);
            return 1;
        }

        int attributeChanged(lua_State* lua)
        {
            const auto& [view, node] = self(lua);
            view->signal(node, true, checkString(lua, 2)).push(lua);
            return 1;
        }
    }
}
