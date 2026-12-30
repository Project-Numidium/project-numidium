#include "networkview.hpp"
#include "actorpresentation.hpp"
#include "classes/services/morrowindcharacterservice.hpp"
#include "inventoryadapter.hpp"
#include <components/misc/vector.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/inputmanager.hpp"
#include "../mwbase/soundmanager.hpp"
#include "../mwbase/world.hpp"
#include "../mwbase/windowmanager.hpp"
#include "../mwinput/actions.hpp"
#include "../mwgui/windowmanagerimp.hpp"
#include "../mwrender/maprenderer.hpp"
#include "../mwmechanics/movement.hpp"
#include "../mwphysics/raycasting.hpp"
#include "../mwrender/animation.hpp"
#include "../mwrender/camera.hpp"
#include "../mwrender/renderingmanager.hpp"
#include "../mwstate/statemanagerimp.hpp"
#include "../mwworld/cell.hpp"
#include "../mwworld/cellstore.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/datetimemanager.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/globals.hpp"
#include "../mwworld/manualref.hpp"
#include "../mwworld/worldmodel.hpp"
#include "client.hpp"
#include <components/esm/records.hpp>
#include <components/esm3/loadench.hpp>
#include <components/esm3/loadalch.hpp>

#include <components/esm3/loadgmst.hpp>
#include <components/luav2/content.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace LuaV2
{
    namespace
    {
        // Use the same simulation pose as movement. The displayed model can still be
        // interpolating through the waterline after a correction or a cell transition.
        bool swimming(const World& world, const ObjectState& actor, float feetZ)
        {
            const auto level = swimLevel(world, actor, actor.mBounds.mHeight);
            return level && feetZ < *level;
        }

        Point position(const World& world, Network::ActorId id)
        {
            const auto actor = world.find("actor:" + std::to_string(id));
            if (!actor)
                throw std::runtime_error("Missing replicated actor");
            return actor->mState.mPosition;
        }

        std::optional<ESM::NPC> changedAppearance(const ESM::NPC& base, const Attributes& attributes)
        {
            const auto field = [&](std::string_view key) -> const std::string* {
                const auto it = attributes.find(key);
                return it == attributes.end() ? nullptr : std::get_if<std::string>(&it->second);
            };
            const auto* head = field("Head");
            if (!head)
                return {};
            const auto* hair = field("Hair");
            const auto* race = field("Race");
            const auto sex = attributes.find("Female");
            const auto* female = sex == attributes.end() ? nullptr : std::get_if<bool>(&sex->second);
            if (!hair || !race || !female)
                return {};
            const bool sameHair = hair->empty() ? base.mHair.empty() : base.mHair == *hair;
            if (base.mHead == *head && sameHair && base.mRace == *race && base.isMale() != *female)
                return {};

            ESM::NPC npc = base;
            npc.mRace = ESM::RefId::stringRefId(*race);
            npc.setIsMale(!*female);
            npc.mHead = ESM::RefId::stringRefId(*head);
            npc.mHair = ESM::RefId::stringRefId(*hair);
            if (!isValidAppearance(npc))
                return {};
            return npc;
        }

        void updatePlayerAppearance(MWBase::World& world, const Attributes& attributes)
        {
            const auto& base = *world.getPlayerPtr().get<ESM::NPC>()->mBase;
            if (const auto npc = changedAppearance(base, attributes))
            {
                world.getStore().insert(*npc);
                world.renderPlayer();
            }
        }

        float wrap(float angle)
        {
            return std::remainder(angle, 2 * std::numbers::pi_v<float>);
        }

        void updateLock(MWWorld::CellRef& ref, const Attributes& attributes)
        {
            const auto locked = attributes.find("Locked");
            if (locked == attributes.end())
                return;
            if (locked->second == Value(false))
            {
                if (ref.isLocked())
                    ref.unlock();
                return;
            }
            const auto level = attributes.find("LockLevel");
            const auto* value = level == attributes.end() ? nullptr : std::get_if<double>(&level->second);
            const int difficulty = value && std::isfinite(*value)
                ? static_cast<int>(std::clamp(*value, 0.0, double(std::numeric_limits<int>::max())))
                : 100;
            if (!ref.isLocked() || ref.getLockLevel() != difficulty)
                ref.lock(difficulty);
        }

        void updateDoor(MWBase::World& world, const MWWorld::Ptr& ptr, float progress)
        {
            if (ptr.getCellRef().getTeleport())
                return;

            auto rotation = ptr.getCellRef().getPosition().asRotationVec3();
            rotation.z() += progress * (std::numbers::pi_v<float> / 2);
            if (rotation.z() != ptr.getRefData().getPosition().rot[2])
                world.rotateObject(ptr, rotation, MWBase::RotationFlag_replicated);
        }

        ESM::Position transform(const Network::ActorState& actor)
        {
            return { { static_cast<float>(actor.mX), static_cast<float>(actor.mY), static_cast<float>(actor.mZ) },
                { actor.mPitch, 0, actor.mYaw } };
        }
    }

    NetworkView::NetworkView(Network::Session& session, MWState::StateManager& state, Client& client, unsigned id)
        : mSession(session)
        , mSessionId(id | 0x80000000u)
        , mLocal(session.assignment().value().mActor)
        , mWorld(session.connectedClient().world())
        , mAccepted(session.connectedClient().actors().at(mLocal))
        , mLocalGrounded(mAccepted.mGrounded)
    {
        const auto actor = mWorld->find("actor:" + std::to_string(mLocal));
        const auto cell = actor ? mWorld->find(actor->mState.mParent) : nullptr;
        if (!cell || cell->mState.mKind != Kind::Cell || cell->mState.mName.empty())
            throw std::runtime_error("Missing assigned interior");

        // NetworkService excludes the engine's leading builtin.nscripts from the session manifest.
        const auto& files = MWBase::Environment::get().getWorld()->getContentFiles();
        if (!files.empty() && files.front() == "builtin.nscripts")
            mContentOffset = 1;
        if (files.size() != session.content().size() + mContentOffset)
            throw std::runtime_error("Client and session content indices disagree");

        const auto view = actor->mState.mAttributes.find("InitialThirdPerson");
        state.prepareWorldSession(cell->mState.mName, transform(mAccepted),
            view != actor->mState.mAttributes.end() && view->second == Value(true));
        auto& world = *MWBase::Environment::get().getWorld();
        mWorld->mActivationDistance = world.getMaxActivationDistance();
        mPlayerPrototype = *world.getPlayerPtr().get<ESM::NPC>()->mBase;
        mPlayerPrototype.mId = {};
        mPlayerPrototype.mScript = {};
        updatePlayerAppearance(world, actor->mState.mAttributes);
        mCell = actor->mState.mParent;
        updateLoadedCells();
        updatePlayerEquipment();
        for (const auto& setting : MWBase::Environment::get().getESMStore()->get<ESM::GameSetting>())
            addGameSetting(*mWorld, setting);
        if (!session.isSinglePlayer())
        {
            mPrediction.emplace(mLocal, position(*mWorld, mLocal), mAccepted.mInertia, mAccepted.mRecovery);
            client.runtime().withState([&](lua_State* lua) { mRules.loadRules(lua, *mWorld); });
        }
        updateMenuAccess(actor->mState.mAttributes);
        mPresentation = std::make_shared<ActorPresentation>();
        updateEnvironment(0);
        presentDestination(mAccepted);
        // Discard deferred orbit rotation from the previous session before the first input sample.
        world.getCamera()->instantTransition();
        mWorld->mDisabledChanged = [this](const ObjectState&) { mVisibilityDirty = true; };
    }

    NetworkView::~NetworkView()
    {
        mWorld->mDisabledChanged = {};
        mWorld->mRenderTime.reset();
    }

    void NetworkView::presentDestination(const Network::ActorState& accepted)
    {
        // changeToCell leaves positioning to the server. Apply the snapshot even
        // when a modal has paused the first movement step in the new cell.
        auto& world = *MWBase::Environment::get().getWorld();
        const auto player = world.getPlayerPtr();
        const auto actor = mWorld->find("actor:" + std::to_string(mLocal));
        const auto& feet = actor->mState.mPosition;
        world.moveObject(player, player.getCell(), { feet.mX, feet.mY, feet.mZ });
        world.rotateObject(player, transform(accepted).asRotationVec3());

        beginSceneFrame(0);
        const Movement initial;
        mPresentation->observe(actor, player, swimming(*mWorld, actor->mState, feet.mZ), &initial, accepted.mGrounded);
        mPresentation->finishFrame();
    }

    void NetworkView::beginSceneFrame(float seconds)
    {
        mVisibilityDirty = false;
        updateLoadedCells();
        auto& world = *MWBase::Environment::get().getWorld();
        for (const auto id : mWorld->mSuppressedPlacements)
        {
            const auto ptr = findPlacedObject(id);
            if (!ptr.isEmpty() && ptr.getRefData().isEnabled() && world.getActiveCells().contains(ptr.getCell()))
                world.disable(ptr);
        }
        mPresentation->beginFrame(seconds, mClock.simulationSeconds());
        updateResidents(seconds);
        updateRemotes(seconds);
        updateItems();
    }

    void NetworkView::beginGameplay(Client& client)
    {
        const auto& identity = *mSession.assignment();
        auto& windows = static_cast<MWGui::WindowManager&>(*MWBase::Environment::get().getWindowManager());
        windows.mapRenderer().openAtlas(mSession.userData() / "maps" / identity.mWorld.toString()
            / (identity.mCharacter.toString() + ".sqlite3"), !mSession.isSinglePlayer());
        client.ui().mMultiplayer = !mSession.isSinglePlayer();
        client.startWorldUi(mWorld, mSession.assignment()->mCharacter.toString(),
            [this](const ObjectState& object) { return resolve(object); }, mPresentation);
    }

    std::optional<Physics::Hit> NetworkView::cast(const Physics::Query& query) const
    {
        return MWBase::Environment::get().getWorld()->getRayCasting()->castWorld(query);
    }

    std::string NetworkView::networkObjectId(ESM::FormId ref) const
    {
        if (ref.mContentFile < mContentOffset)
            return {};
        ref.mContentFile -= mContentOffset;
        return std::to_string(ref.toUint32());
    }

    MWWorld::Ptr NetworkView::findPlacedObject(std::uint32_t id) const
    {
        auto ref = ESM::FormId::fromUint32(id);
        if (ref.mContentFile >= static_cast<int>(mSession.content().size()))
            return {};
        ref.mContentFile += mContentOffset;
        return MWBase::Environment::get().getWorldModel()->getPtr(ref);
    }

    void NetworkView::updateLoadedCells()
    {
        auto& world = *MWBase::Environment::get().getWorld();
        const auto& active = world.getActiveCells();
        std::map<std::string, MWWorld::CellStore*> cells;
        for (auto* cell : active)
        {
            const auto id = cell->isExterior() ? "cell:" + cell->getCell()->getId().serializeText() : mCell;
            cells.emplace(id, cell);
        }
        if (cells == mLoadedCells)
            return;

        std::erase_if(mPlacedItems, [&](const auto& entry) { return !active.contains(entry.second.getCell()); });
        for (const auto& [id, cell] : cells)
        {
            if (mLoadedCells.contains(id) && mLoadedCells.at(id) == cell)
                continue;
            cell->forEach([&](const MWWorld::Ptr& ptr) {
                const auto ref = ptr.getCellRef().getRefNum();
                if (!ref.hasContentFile())
                    return true;
                const auto key = networkObjectId(ref);
                if (key.empty())
                    return true;
                if (ptr.getClass().isItem(ptr))
                    mPlacedItems.emplace(key, ptr);
                else if (ptr.getClass().isActor() && ptr != world.getPlayerPtr() && !mWorld->find(key))
                    world.disable(ptr);
                return true;
            });
        }
        mLoadedCells = std::move(cells);
        mWorld->mInventoryDirty = true;
    }

    MWWorld::CellStore* NetworkView::remoteCell(Network::ActorId id) const
    {
        const auto node = mWorld->find("actor:" + std::to_string(id));
        if (!node)
            return nullptr;
        const auto it = mLoadedCells.find(node->mState.mParent);
        return it == mLoadedCells.end() ? nullptr : it->second;
    }

    void NetworkView::changeCell(const std::string& cell, const Network::ActorState& accepted)
    {
        const auto node = mWorld->find(cell);
        if (!node || node->mState.mKind != Kind::Cell)
            throw std::runtime_error("Missing destination cell");

        auto& world = *MWBase::Environment::get().getWorld();
        const bool crossing = accepted.mTravelSequence == mAccepted.mTravelSequence && mLoadedCells.contains(cell)
            && sharesSpace(mCell, cell)
            && (transform(accepted).asVec3() - world.getPlayerPtr().getRefData().getPosition().asVec3()).length2() < 512 * 512;
        if (!crossing)
        {
            for (const auto& [id, remote] : mRemotes)
                world.deleteObject(remote.mPtr);
            mRemotes.clear();
            for (const auto& [id, resident] : mResidents)
                if (resident.mCreated)
                    world.deleteObject(resident.mPtr);
            mResidents.clear();
            for (const auto& [id, item] : mDroppedItems)
                world.deleteObject(item);
            mDroppedItems.clear();
            mPlacedItems.clear();
            mLoadedCells.clear();
            for (const auto& [key, loop] : mLoops)
                MWBase::Environment::get().getSoundManager()->stopSound3D(loop.first, ESM::RefId::stringRefId(loop.second));
            mLoops.clear();
        }
        if (crossing)
            world.moveObject(world.getPlayerPtr(), mLoadedCells.at(cell), transform(accepted).asVec3());
        else
        {
            world.changeToCell(ESM::RefId::deserializeText(node->mState.mName), transform(accepted), false);
            mAccepted = accepted;
            if (mPrediction)
                mPrediction.emplace(mLocal, position(*mWorld, mLocal), accepted.mInertia, accepted.mRecovery);
            mLocalSpeed = 0;
            mLocalGrounded = accepted.mGrounded;
        }
        mCell = cell;
    }

    namespace
    {
        ESM::EffectList nativeEffects(const RecordData& record)
        {
            std::vector<ESM::ENAMstruct> effects;
            for (const auto& row : record.mEffects)
            {
                const auto ref = [&](const char* field) {
                    const auto& id = std::get<std::string>(row.at(field));
                    return id.empty() ? ESM::RefId{} : ESM::RefId::deserializeText(id);
                };
                const auto number = [&](const char* field) { return static_cast<int>(std::get<double>(row.at(field))); };
                effects.push_back({ ref("EffectId"), ref("SkillId"), ref("AttributeId"), number("Range"), number("Area"),
                    number("Duration"), number("Min"), number("Max") });
            }
            ESM::EffectList result;
            result.populate(effects);
            return result;
        }
    }

    ESM::RefId NetworkView::nativeRecordId(const std::string& key)
    {
        const auto dynamic = mWorld->mDynamicRecords.find(key);
        if (dynamic == mWorld->mDynamicRecords.end())
            return ESM::RefId::deserializeText(key.substr(7));

        const auto& state = dynamic->second->mState;
        auto& native = mItemRecords[key];
        if (!native.mId.empty() && native.mRevision == state.mRevision)
            return native.mId;

        // Native objects retain pointers to these records. Use a local generated ID so that a
        // server's record name cannot overwrite content or collide with another session.
        auto& store = MWBase::Environment::get().getWorld()->getStore();
        if (state.mRecordData->mCollection == "Enchantments")
        {
            ESM::Enchantment enchantment;
            enchantment.blank();
            const auto value = [&](const char* field) { return static_cast<int>(std::get<double>(state.mAttributes.at(field))); };
            enchantment.mData = { value("Type"), value("Cost"), value("Charge"), value("Flags") };
            enchantment.mEffects = nativeEffects(*state.mRecordData);
            native.mId = store.insert(enchantment)->mId;
            native.mRevision = state.mRevision;
            return native.mId;
        }
        const auto source = state.mRecord.empty() ? ESM::RefId{} : ESM::RefId::deserializeText(state.mRecord.substr(7));
        const auto spawnRecord = [&]<class T>() {
            auto record = *store.get<T>().find(source);
            record.mName = state.mName;
            if constexpr (std::is_same_v<T, ESM::Container>)
                if (state.mAttributes.contains("Capacity"))
                    record.mWeight = float(std::get<double>(state.mAttributes.at("Capacity")));
            native.mRevision = state.mRevision;
            native.mId = store.insert(record)->mId;
            return native.mId;
        };
        if (state.mRecordData->mCollection == "NPCs")
            return spawnRecord.template operator()<ESM::NPC>();
        if (state.mRecordData->mCollection == "Creatures")
            return spawnRecord.template operator()<ESM::Creature>();
        if (state.mRecordData->mCollection == "Containers")
            return spawnRecord.template operator()<ESM::Container>();
        const auto materialize = [&]<class T>() {
            T item;
            if (source.empty())
                item.blank();
            else
                item = *store.get<T>().find(source);
            if constexpr (std::is_same_v<T, ESM::Potion>)
            {
                item.mData.mFlags = 0;
                item.mEffects = nativeEffects(*state.mRecordData);
            }
            if constexpr (requires { item.mEnchant; })
                if (const auto it = state.mAttributes.find("EnchantmentId"); it != state.mAttributes.end())
                    item.mEnchant = nativeRecordId("record:" + std::get<std::string>(it->second));
            item.mName = state.mName;
            item.mModel = state.mModel;
            if (const auto it = state.mAttributes.find("Icon"); it != state.mAttributes.end())
                item.mIcon = std::get<std::string>(it->second);
            if (const auto it = state.mAttributes.find("Value"); it != state.mAttributes.end())
                item.mData.mValue = static_cast<decltype(item.mData.mValue)>(std::get<double>(it->second));
            if (const auto it = state.mAttributes.find("Weight"); it != state.mAttributes.end())
                item.mData.mWeight = static_cast<float>(std::get<double>(it->second));

            if (native.mId.empty() || native.mModel != state.mModel)
                native.mId = store.insert(item)->mId;
            else
            {
                item.mId = native.mId;
                store.overrideRecord(item);
            }
            native.mModel = state.mModel;
            native.mRevision = state.mRevision;
            return native.mId;
        };

        if (source.empty() && state.mRecordData->mCollection == "Potions")
            return materialize.template operator()<ESM::Potion>();
        switch (store.find(source))
        {
            case ESM::REC_APPA:
                return materialize.template operator()<ESM::Apparatus>();
            case ESM::REC_ARMO:
                return materialize.template operator()<ESM::Armor>();
            case ESM::REC_BOOK:
                return materialize.template operator()<ESM::Book>();
            case ESM::REC_CLOT:
                return materialize.template operator()<ESM::Clothing>();
            case ESM::REC_INGR:
                return materialize.template operator()<ESM::Ingredient>();
            case ESM::REC_LIGH:
                return materialize.template operator()<ESM::Light>();
            case ESM::REC_LOCK:
                return materialize.template operator()<ESM::Lockpick>();
            case ESM::REC_MISC:
                return materialize.template operator()<ESM::Miscellaneous>();
            case ESM::REC_ALCH:
                return materialize.template operator()<ESM::Potion>();
            case ESM::REC_PROB:
                return materialize.template operator()<ESM::Probe>();
            case ESM::REC_REPA:
                return materialize.template operator()<ESM::Repair>();
            case ESM::REC_WEAP:
                return materialize.template operator()<ESM::Weapon>();
            default:
                throw std::runtime_error("Unknown runtime item source");
        }
    }

    void NetworkView::applyEquipment(const MWWorld::Ptr& ptr, const ObjectState& gear, bool resident)
    {
        ObjectState appearance;
        for (const auto& [slot, record] : gear.mSlots)
            appearance.mSlots[slot] = "record:" + nativeRecordId(record).serializeText();
        applyAppearance(ptr, appearance, resident);
    }

    void NetworkView::updatePlayerEquipment()
    {
        if (!mWorld->mInventoryDirty)
            return;
        if (const auto gear = mWorld->find("equipment:actor:" + std::to_string(mLocal)))
            applyEquipment(MWBase::Environment::get().getWorld()->getPlayerPtr(), gear->mState);
    }

    void NetworkView::updateItems()
    {
        if (!mWorld->mInventoryDirty)
            return;
        mWorld->mInventoryDirty = false;
        const auto& env = MWBase::Environment::get();
        auto& world = *env.getWorld();
        const auto actor = mWorld->find("actor:" + std::to_string(mLocal));
        if (!actor)
            return;
        for (const auto& [id, remote] : mRemotes)
            if (const auto gear = mWorld->find("equipment:actor:" + std::to_string(id)))
                applyEquipment(remote.mPtr, gear->mState);

        // A native placement remains available for paging when its cell leaves
        // replication. Only an authoritative absence in a subscribed cell is a pickup.
        for (const auto& [key, ptr] : mPlacedItems)
        {
            const auto cell = ptr.getCell()->isExterior() ? "cell:" + ptr.getCell()->getCell()->getId().serializeText() : mCell;
            if (!mWorld->mActiveCells.contains(cell))
                continue;
            const auto item = mWorld->find(key);
            if (!item || !item->mState.mStack || item->mState.mParent != cell)
                world.disable(ptr);
        }

        std::erase_if(mDroppedItems, [&](const auto& entry) {
            const auto item = mWorld->find(entry.first);
            if (item && item->mState.mStack && mLoadedCells.contains(item->mState.mParent))
            {
                const auto* cell = mLoadedCells.at(item->mState.mParent);
                const auto placed = mPlacedItems.find(entry.first);
                if (entry.second.getCell() == cell && (placed == mPlacedItems.end() || placed->second.getCell() != cell)
                    && entry.second.getCellRef().getRefId() == nativeRecordId(item->mState.mRecord))
                    return false;
            }
            world.deleteObject(entry.second);
            return true;
        });
        for (const auto& [key, node] : mWorld->objects())
        {
            const auto& item = node->mState;
            if (!item.mStack)
                continue;
            const auto cell = mLoadedCells.find(item.mParent);
            if (cell == mLoadedCells.end())
                continue;
            ESM::Position transform{};
            transform.pos[0] = item.mPosition.mX;
            transform.pos[1] = item.mPosition.mY;
            transform.pos[2] = item.mPosition.mZ;
            transform.rot[0] = item.mRotation.mX;
            transform.rot[1] = item.mRotation.mY;
            transform.rot[2] = item.mRotation.mZ;
            const auto placed = mPlacedItems.find(key);
            auto& ptr = placed != mPlacedItems.end() && placed->second.getCell() == cell->second
                ? placed->second : mDroppedItems[key];
            if (ptr.isEmpty())
            {
                const auto record = nativeRecordId(item.mRecord);
                const MWWorld::ManualRef ref(*env.getESMStore(), record);
                ptr = world.placeObject(ref.getPtr(), cell->second, transform);
            }
            else
            {
                if (ptr.getRefData().getPosition().asVec3() != transform.asVec3())
                    ptr = world.moveObject(ptr, cell->second, transform.asVec3());
                if (ptr.getRefData().getPosition().asRotationVec3() != transform.asRotationVec3())
                    world.rotateObject(ptr, transform.asRotationVec3());
            }
            const auto flag = item.mAttributes.find("Disabled");
            const bool disabled = flag != item.mAttributes.end() && flag->second == Value(true);
            if (disabled && ptr.getRefData().isEnabled())
                world.disable(ptr);
            else if (!disabled && !ptr.getRefData().isEnabled())
                world.enable(ptr);
            if (ptr.getCellRef().getCount() != static_cast<int>(item.mStack->mCount))
                ptr.getCellRef().setCount(static_cast<int>(item.mStack->mCount));
        }
    }

    void NetworkView::updateMenuAccess(const Attributes& flags)
    {
        const auto enabled = [&](std::string_view key) {
            auto it = flags.find(key);
            return it == flags.end() || it->second == Value(true);
        };
        int allowed = MWGui::GW_None;
        if (enabled("InventoryMenuEnabled"))
            allowed |= MWGui::GW_Inventory;
        if (enabled("MagicMenuEnabled"))
            allowed |= MWGui::GW_Magic;
        if (enabled("MapMenuEnabled"))
            allowed |= MWGui::GW_Map;
        if (enabled("StatsMenuEnabled"))
            allowed |= MWGui::GW_Stats;
        if (allowed == mAllowedMenus)
            return;

        auto& windows = *MWBase::Environment::get().getWindowManager();
        if (mAllowedMenus & ~allowed)
            windows.disallowAll();
        if (allowed)
            windows.allow(static_cast<MWGui::GuiWindow>(allowed));
        mAllowedMenus = allowed;
    }

    void NetworkView::updateEnvironment(double frameSeconds)
    {
        const auto clock = mWorld->find("simulation");
        if (!clock)
            return;
        const auto& time = clock->mState.mAttributes;
        auto& world = *MWBase::Environment::get().getWorld();
        if (time.contains("Hour") && time.contains("TimeScale"))
        {
            const auto number = [&](const char* field) { return std::get<double>(time.at(field)); };
            const double gameSeconds = (number("DaysPassed") * 24 + number("Hour")) * 3600;
            if (mClock.advance({ number("Seconds"), gameSeconds, number("TimeScale") }, frameSeconds))
            {
                using Globals = MWWorld::Globals;
                world.setGlobalInt(Globals::sYear, static_cast<int>(number("Year")));
                world.setGlobalInt(Globals::sMonth, static_cast<int>(number("Month")) - 1);
                world.setGlobalInt(Globals::sDay, static_cast<int>(number("Day")));
                world.setGlobalInt(Globals::sDaysPassed, static_cast<int>(number("DaysPassed")));
                world.setGlobalFloat(Globals::sGameHour, static_cast<float>(number("Hour")));
            }
            mWorld->mRenderTime = World::RenderTime{ mClock.renderedSeconds(), mClock.renderedSimulationSeconds() };
            world.getTimeManager()->setRenderingGameTime(mWorld->mRenderTime->mGameSeconds);
        }
    }

    void NetworkView::updateLoops()
    {
        const auto& env = MWBase::Environment::get();
        auto sound = env.getSoundManager();
        std::erase_if(mLoops, [&](const auto& entry) {
            const auto node = mWorld->find(entry.first);
            const auto& [ptr, name] = entry.second;
            if (node && mLoadedCells.contains(node->mState.mParent))
            {
                const auto& attributes = node->mState.mAttributes;
                if (attributes.contains("LoopSound") && attributes.at("LoopSound") == Value(name)
                    && (!attributes.contains("Disabled") || attributes.at("Disabled") != Value(true)))
                    return false;
            }
            sound->stopSound3D(ptr, ESM::RefId::stringRefId(name));
            return true;
        });
        for (const auto& [id, node] : mWorld->objects())
        {
            const auto& state = node->mState;
            const auto& values = state.mAttributes;
            if (!mLoadedCells.contains(state.mParent) || !state.mNetworkId || !values.contains("LoopSound") || mLoops.contains(id)
                || (values.contains("Disabled") && values.at("Disabled") == Value(true)))
                continue;
            const auto* name = std::get_if<std::string>(&values.at("LoopSound"));
            const auto ptr = findPlacedObject(state.mNetworkId);
            if (!name || ptr.isEmpty())
                continue;
            const auto parameter = [&](const char* key) {
                const auto* value = values.contains(key) ? std::get_if<double>(&values.at(key)) : nullptr;
                return value ? static_cast<float>(std::clamp(*value, 0.0, 4.0)) : 1.f;
            };
            sound->playSound3D(ptr, ESM::RefId::stringRefId(*name), parameter("LoopVolume"), parameter("LoopPitch"),
                MWSound::Type::Sfx, MWSound::PlayMode::Loop);
            mLoops.emplace(id, std::pair{ ptr, *name });
        }
    }

    void NetworkView::updateResidents(float dt)
    {
        const auto& env = MWBase::Environment::get();
        auto& world = *env.getWorld();
        std::erase_if(mResidents, [&](const auto& entry) {
            const auto node = mWorld->find(entry.first);
            if (node && mLoadedCells.contains(node->mState.mParent))
                return false;
            if (entry.second.mCreated)
                world.deleteObject(entry.second.mPtr);
            else if (!entry.second.mPtr.isEmpty() && entry.second.mPtr.getClass().isActor())
                world.disable(entry.second.mPtr);
            return true;
        });
        for (const auto& [id, node] : mWorld->objects())
        {
            const auto& state = node->mState;
            if (state.mKind != Kind::NPC && state.mKind != Kind::Creature
                && state.mKind != Kind::Container && state.mKind != Kind::Activator && state.mKind != Kind::Door
                && state.mKind != Kind::Static)
                continue;
            const auto cell = mLoadedCells.find(state.mParent);
            if (cell == mLoadedCells.end())
                continue;
            const auto& attributes = state.mAttributes;
            auto& resident = mResidents[id];
            auto& ptr = resident.mPtr;
            const bool initial = ptr.isEmpty() || !ptr.getRefData().isEnabled();
            const auto& pos = state.mPosition;
            const auto& rot = state.mRotation;
            if (ptr.isEmpty())
            {
                if (state.mNetworkId < 0xff000000u)
                    ptr = findPlacedObject(state.mNetworkId);
                if (state.mNetworkId >= 0xff000000u
                    || ((ptr.isEmpty() || ptr.getCell() != cell->second)
                        && attributes.contains("Transferred")))
                {
                    const MWWorld::ManualRef ref(
                        *env.getESMStore(), nativeRecordId(state.mRecord));
                    const ESM::Position placement{ { pos.mX, pos.mY, pos.mZ }, { rot.mX, rot.mY, rot.mZ } };
                    ptr = world.placeObject(ref.getPtr(), cell->second, placement);
                    resident.mCreated = true;
                }
            }
            if (ptr.isEmpty() || !world.getActiveCells().contains(ptr.getCell()))
                continue;
            const bool disabled = attributes.contains("Disabled") && attributes.at("Disabled") == Value(true);
            if (disabled)
            {
                if (ptr.getRefData().isEnabled())
                    world.disable(ptr);
                continue;
            }
            if (!ptr.getRefData().isEnabled())
                world.enable(ptr);
            if (state.mKind == Kind::Door || state.mKind == Kind::Container)
                updateLock(ptr.getCellRef(), attributes);
            if (state.mKind == Kind::Door)
            {
                if (initial || resident.mMotion != state.mMotion || resident.mOpen != state.mOpen)
                {
                    resident.mOpen = state.mOpen;
                    resident.mMotion = state.mMotion;
                    resident.mElapsed = 0;
                }
                else if (resident.mMotion && !resident.mMotion->mPaused)
                    resident.mElapsed += dt;
                else
                    continue;

                const float progress = resident.mMotion ? resident.mMotion->sample(resident.mElapsed)
                                                        : (state.mOpen ? 1.f : 0.f);
                updateDoor(world, ptr, progress);
                continue;
            }
            if (state.mKind == Kind::Container || state.mKind == Kind::Activator || state.mKind == Kind::Static)
                continue;
            // The local content transform is not a previous simulation frame.
            const auto current = ptr.getRefData().getPosition().asVec3();
            const Misc::Vec3f target(pos.mX, pos.mY, pos.mZ);
            const auto delta = target - current;
            const float blend = initial || dt == 0 ? 1.f : 1.f - std::exp(-dt * 20);
            if (initial || delta.length2() > 65536)
            {
                if (current != target)
                    ptr = world.moveObject(ptr, target);
            }
            else if (delta.length2() > 0.01f)
                ptr = world.moveObject(ptr, current + delta * blend);

            const float yaw = ptr.getRefData().getPosition().rot[2];
            const float turn = wrap(rot.mZ - yaw);
            if (std::abs(turn) > 0.001f)
                world.rotateObject(ptr, { rot.mX, rot.mY, yaw + turn * blend });

            if (const auto gear = mWorld->find("equipment:" + id);
                gear && gear->mState.mRevision != resident.mGearRevision && ptr.getClass().hasInventoryStore(ptr))
            {
                applyEquipment(ptr, gear->mState, true);
                resident.mGearRevision = gear->mState.mRevision;
            }
            mPresentation->observe(node, ptr, swimming(*mWorld, node->mState, node->mState.mPosition.mZ));
        }
    }

    void NetworkView::updateRemotes(float dt)
    {
        const auto& env = MWBase::Environment::get();
        auto& world = *env.getWorld();
        const auto& roster = mSession.connectedClient().actors();
        std::erase_if(mRemotes, [&](auto& item) {
            if (roster.contains(item.first) && remoteCell(item.first))
                return false;
            world.deleteObject(item.second.mPtr);
            return true;
        });

        const float blend = 1.f - std::exp(-dt / 0.05f);
        for (const auto& [id, actor] : roster)
        {
            auto* cell = remoteCell(id);
            if (id == mLocal || !cell)
                continue;
            auto& remote = mRemotes[id];
            auto target = transform(actor);
            const auto feet = position(*mWorld, id);
            target.pos[0] = feet.mX;
            target.pos[1] = feet.mY;
            target.pos[2] = feet.mZ;
            // Each remote needs its own base record. Editing the local Player record must not change other avatars.
            const auto node = mWorld->find("actor:" + std::to_string(id));
            auto& record = mAvatarRecords[id];
            auto& store = world.getStore();
            const auto& base = record.empty() ? mPlayerPrototype : *store.get<ESM::NPC>().find(record);
            if (const auto npc = changedAppearance(base, node->mState.mAttributes))
            {
                if (!remote.mPtr.isEmpty())
                {
                    world.deleteObject(remote.mPtr);
                    remote.mPtr = {};
                }
                record = record.empty() ? store.insert(*npc)->mId : store.overrideRecord(*npc)->mId;
            }
            if (remote.mPtr.isEmpty())
            {
                if (record.empty())
                    record = store.insert(mPlayerPrototype)->mId;
                const MWWorld::ManualRef avatar(store, record);
                remote.mPtr = world.placeObject(avatar.getPtr(), cell, target);
                mWorld->mInventoryDirty = true;
                remote.mPosition = target.asVec3();
                remote.mRotation = target.asRotationVec3();
            }
            const auto distance = target.asVec3() - remote.mPosition;
            remote.mPosition += distance * (distance.length2() > 256 * 256 ? 1.f : blend);
            remote.mRotation.x() += (actor.mPitch - remote.mRotation.x()) * blend;
            remote.mRotation.z() += wrap(actor.mYaw - remote.mRotation.z()) * blend;
            remote.mPtr = world.moveObject(remote.mPtr, remote.mPosition);
            world.rotateObject(remote.mPtr, remote.mRotation);
            mPresentation->observe(node, remote.mPtr,
                swimming(*mWorld, node->mState, node->mState.mPosition.mZ));
        }
    }

    MWWorld::Ptr NetworkView::resolve(const ObjectState& object) const
    {
        const auto& id = object.mId;
        if (const auto it = mResidents.find(id); it != mResidents.end())
            return it->second.mPtr;
        if (const auto it = mDroppedItems.find(id); it != mDroppedItems.end())
            return it->second;
        if (const auto it = mPlacedItems.find(id); it != mPlacedItems.end())
            return it->second;
        if (object.mKind == Kind::Actor)
        {
            if (id == "actor:" + std::to_string(mLocal))
                return MWBase::Environment::get().getWorld()->getPlayerPtr();
            for (const auto& [key, remote] : mRemotes)
                if (id == "actor:" + std::to_string(key))
                    return remote.mPtr;
            return {};
        }
        return object.mNetworkId ? findPlacedObject(object.mNetworkId) : MWWorld::Ptr{};
    }

    std::string NetworkView::objectId(const MWWorld::Ptr& focus) const
    {
        if (focus.isEmpty())
            return {};
        for (const auto& [id, remote] : mRemotes)
            if (remote.mPtr == focus)
                return "actor:" + std::to_string(id);
        for (const auto& [id, resident] : mResidents)
            if (resident.mPtr == focus)
                return id;
        for (const auto& [id, item] : mDroppedItems)
            if (item == focus)
                return id;
        return networkObjectId(focus.getCellRef().getRefNum());
    }

    void NetworkView::endAttack(bool cancel)
    {
        if (!mUsingWeapon)
            return;
        mUsingWeapon = false;
        const auto action = cancel ? CombatAction::CancelAttack : CombatAction::ReleaseAttack;
        mWorld->mCombatRequests.push_back({ ++mWorld->mNextCombatRequest, action, {} });
        mWorld->mPredictedAttack = mWorld->mCombatRequests.back();
    }

    void NetworkView::updateCombat(Client& client, bool enabled)
    {
        const auto& actions = client.controls().actions();
        // A forced return to the relaxed stance must still work when actions are disabled.
        if (actions && actions->mStance == "Nothing")
        {
            mStance = actions->mStance;
            endAttack(true);
            return;
        }
        if (!actions || !enabled)
        {
            endAttack(true);
            return;
        }
        if (!actions->mStance.empty())
            mStance = actions->mStance;

        if (mStance == "Weapon")
        {
            if (!mUsingWeapon && (actions->mUse || actions->mUsePressed) && mWorld->mCombatRequests.size() < 8)
            {
                mWorld->mCombatRequests.push_back(
                    { ++mWorld->mNextCombatRequest, CombatAction::BeginAttack, actions->mAttackType });
                mWorld->mPredictedAttack = mWorld->mCombatRequests.back();
                mUsingWeapon = true;
            }
            if (!actions->mUse)
                endAttack(false);
            return;
        }
        endAttack(true);
        if (!actions->mUse || mWorld->mCombatRequests.size() >= 8)
            return;
        if (mStance == "Spell" && !mWorld->mSelectedMagic.empty())
            mWorld->mCombatRequests.push_back(
                { ++mWorld->mNextCombatRequest, mWorld->mSelectedItem ? CombatAction::Enchantment : CombatAction::Cast,
                    mWorld->mSelectedMagic });
    }

    void NetworkView::activateFocus(Client& client)
    {
        auto& world = *MWBase::Environment::get().getWorld();
        const auto focus = client.updateFocusObject();
        const auto target = objectId(focus);
        if (target.empty())
            return;
        const auto& hit = world.getFocusRay().mHitPos;
        const InteractionFocus aim{ mSession.movementSequence(), Physics::Point{ hit.x(), hit.y(), hit.z() } };
        const auto object = mWorld->find(target);
        const bool corpse = object && object->mState.mAttributes.contains("Dead")
            && object->mState.mAttributes.at("Dead") == Value(true);
        if (!focus.isEmpty() && !corpse && (focus.getType() == ESM::REC_DOOR || focus.getType() == ESM::REC_ACTI || focus.getClass().isActor()))
            mSession.connectedClient().requestActivation(target, aim);
        else if (!focus.isEmpty() && mWorld->mInventoryRequests.size() < 16)
        {
            if (object && (object->mState.mStack || object->mState.mKind == Kind::Container || corpse))
            {
                const auto& item = object->mState;
                mWorld->mInventoryRequests.push_back(
                    { .mAction = item.mStack ? InventoryAction::Pickup : InventoryAction::Open,
                        .mTarget = target,
                        .mCount = item.mStack ? item.mStack->mCount : 1u,
                        .mRevision = item.mRevision,
                        .mSequence = ++mWorld->mNextInventoryRequest, .mFocus = aim });
            }
        }
    }

    bool NetworkView::blocksLook() const
    {
        const auto actor = mWorld->find("actor:" + std::to_string(mLocal));
        if (!actor || mSession.connectedClient().travelPending()
            || actor->mState.mTravelSequence != mAccepted.mTravelSequence)
            return true;
        const auto& flags = actor->mState.mAttributes;
        if (const auto dead = flags.find("Dead"); dead != flags.end() && dead->second == Value(true))
            return true;
        const auto it = flags.find("PlayerLookingDisabled");
        return it != flags.end() && it->second == Value(true);
    }

    void NetworkView::update(ControlState& state, std::span<const int> presses, Client& client)
    {
        const auto& env = MWBase::Environment::get();
        auto& world = *env.getWorld();
        const auto& connection = mSession.connectedClient();
        const auto& accepted = connection.actors().at(mLocal);
        const auto actor = mWorld->find("actor:" + std::to_string(mLocal));
        const auto& cell = actor->mState.mParent;
        const bool arrived = accepted.mTravelSequence != mAccepted.mTravelSequence;
        const bool changedCell = !connection.travelPending() && (mCell != cell || arrived);
        if (changedCell)
            changeCell(cell, accepted);
        const auto player = world.getPlayerPtr();
        auto& rotation = player.getClass().getMovementSettings(player).mRotation;

        const auto& flags = actor->mState.mAttributes;
        const auto disabled = [&](std::string_view key) {
            auto it = flags.find(key);
            return it != flags.end() && it->second == Value(true);
        };
        updatePlayerAppearance(world, flags);
        updateMenuAccess(flags);
        if (mSession.isSinglePlayer() && world.getTimeManager()->isPaused())
        {
            endAttack(true);
            // A paused simulation can still publish a new clock and actor placements.
            // Apply the snapshot before the sky update without extrapolating time.
            const double previous = mClock.renderedSeconds();
            updateEnvironment(0);
            if (changedCell || mVisibilityDirty || mClock.renderedSeconds() != previous)
                presentDestination(accepted);
            else
                updateItems();
            // Keep the last displayed pose. No prediction, interpolation or animation during a private pause.
            rotation[0] = rotation[2] = 0;
            mScripted.reset();
            mSession.takeMovementRequest();
            if (mPrediction)
                mPrediction->cancelJump();
            return;
        }
        state.mPrivate = mSession.isSinglePlayer();
        state.readInput(presses);
        state.mDead = disabled("Dead");
        state.mEnabled = state.mEnabled && !state.mDead && !disabled("PlayerControlsDisabled") && !arrived;
        state.mCameraEnabled = state.mCameraEnabled && !state.mDead && !disabled("PlayerLookingDisabled") && !arrived;
        state.mSession = mSessionId;
        if (!connection.travelPending() && state.mEnabled && std::ranges::find(presses, MWInput::A_Activate) != presses.end())
            activateFocus(client);

        // Keep displaying the departure pose while the ordered destination snapshot is in flight.
        // Network polling and loading must continue, but no input may carry across the handoff.
        if (connection.travelPending() || arrived)
        {
            endAttack(true);
            rotation[0] = rotation[2] = 0;
            if (mPrediction)
                mPrediction->cancelJump();
            mScripted.reset();
            mSession.takeMovementRequest();
            if (connection.travelPending())
                return;
        }
        if (state.mEnabled && mAllowedMenus != MWGui::GW_None
            && std::ranges::find(presses, MWInput::A_Inventory) != presses.end())
            client.ui().mInventoryRequested = true;
        state.mSneaking = mSneaking;
        const auto seconds = std::clamp(state.mDeltaTime, 0.f, 0.1f);
        updateEnvironment(seconds);
        beginSceneFrame(seconds);
        updateLoops();
        if (mPrediction && accepted != mAccepted)
        {
            mAccepted = accepted;
            const auto input = mPrediction->reconcile(mRules, accepted, position(*mWorld, mLocal));
            // Restore vetoed facing unless the player has already looked elsewhere.
            if (input && std::abs(wrap(state.mYaw - input->mYaw)) < 0.0001f
                && std::abs(state.mPitch - input->mPitch) < 0.0001f)
            {
                state.mYaw = accepted.mYaw;
                state.mPitch = accepted.mPitch;
            }
        }
        const auto swimmingNow = [&] {
            return swimming(*mWorld, actor->mState,
                mPrediction ? mPrediction->position().z() : actor->mState.mPosition.mZ);
        };
        state.mSwimming = swimmingNow();
        state.mGrounded = mPrediction ? mPrediction->grounded() : mLocalGrounded;
        state.mCurrentSpeed = mPrediction ? mPrediction->speed() : mLocalSpeed;

        state.mFightingEnabled = !disabled("PlayerFightingDisabled");
        state.mThirdPerson = world.getCamera()->controller().mPrimary == MWRender::Camera::Mode::ThirdPerson;
        state.mStance = mStance;
        state.mInStance = mStance != "Nothing";
        auto input = client.controls().sample(state, presses, client.ui().mWorldInput.get()).value_or(Movement{});
        updateCombat(client, state.mEnabled);
        if (const auto scripted = mSession.takeMovementRequest())
            mScripted = scripted;
        if (mScripted)
            input = *mScripted;
        if (!state.mEnabled)
        {
            mScripted.reset();
            input = Movement{ .mSneak = mSneaking };
        }
        if (arrived || disabled("PlayerLookingDisabled"))
        {
            input.mHasFacing = true;
            input.mYaw = accepted.mYaw;
            input.mPitch = accepted.mPitch;
        }
        if (!input.mHasFacing)
        {
            input.mYaw = wrap(state.mYaw + rotation[2]);
            input.mPitch = std::clamp(state.mPitch + rotation[0], -1.56f, 1.56f);
        }
        rotation[0] = rotation[2] = 0;
        if (!state.mEnabled || disabled("PlayerJumpingDisabled") || !env.getInputManager()->getControlSwitch("playerjumping"))
        {
            input.mJump = false;
            if (mPrediction)
                mPrediction->cancelJump();
        }
        mSneaking = input.mSneak;
        input.mStance = mStance == "Weapon" ? Stance::Weapon : mStance == "Spell" ? Stance::Spell : Stance::Relaxed;
        input.mThirdPerson = world.getCamera()->controller().mPrimary == MWRender::Camera::Mode::ThirdPerson;
        if (mPrediction)
        {
            mPrediction->advance(mRules, seconds, input, [&](const Movement& sample) {
                mScripted.reset();
                return mSession.submitMovement(sample);
            });
            world.moveObject(player, mPrediction->displayPosition());
            world.rotateObject(player, { input.mPitch, 0, input.mYaw });
        }
        else
        {
            mScripted.reset();
            const auto pose = mSession.advanceLocal(seconds, input);
            // Keep the departure pose until the destination cell snapshot is complete.
            if (pose.mActor.mTravelSequence != accepted.mTravelSequence || connection.travelPending())
            {
                mPresentation->finishFrame();
                return;
            }
            mLocalSpeed = pose.mSpeed;
            mLocalGrounded = pose.mActor.mGrounded;
            const auto& feet = pose.mPosition;
            world.moveObject(player, { feet.mX, feet.mY, feet.mZ });
            world.rotateObject(player, { pose.mActor.mPitch, 0, pose.mActor.mYaw });
        }
        mPresentation->observe(actor, player, swimmingNow(), &input,
            mPrediction ? mPrediction->grounded() : mLocalGrounded, mPrediction ? mPrediction->speed() : mLocalSpeed);
        mPresentation->finishFrame();
    }
}
