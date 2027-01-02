#include "worldsession.hpp"
#include "regionstream.hpp"
#include <components/misc/streamingprofile.hpp>
#include <components/luav2/bundle.hpp>
#include <components/luav2/sessionrules.hpp>
#include <components/misc/performance.hpp>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <components/esm3/loadland.hpp>
#include <components/debug/debuglog.hpp>
#include <components/esmloader/worldcontent.hpp>
#include <components/luav2/activation.hpp>
#include <components/luav2/movement.hpp>
#include <components/misc/convert.hpp>
#include <components/misc/strings/algorithm.hpp>
#include <limits>
#include <numbers>
#include <utility>

namespace Network
{
    namespace
    {
        LuaV2::Point findCellSpawn(const EsmLoader::CellContent& content, const std::string& cell,
            const LuaV2::MovementService& rules, std::string_view actor = {})
        {
            const auto& entry = content.mEntry ? *content.mEntry : content.mDoorPosition;
            if (!content.mLand)
                return rules.spawn({ entry.pos[0], entry.pos[1], entry.pos[2] }, cell, false, actor);

            // A cell center may be inside a building, cliff or tree. Search dry land first.
            constexpr int side = ESM::Land::LAND_SIZE;
            constexpr int spacing = ESM::Land::REAL_SIZE / (side - 1);
            for (bool allowWater : { false, true })
                for (int radius = 0; radius <= 28; radius += 4)
                    for (int y = -radius; y <= radius; y += 4)
                        for (int x = -radius; x <= radius; x += 4)
                        {
                            if (std::max(std::abs(x), std::abs(y)) != radius)
                                continue;
                            const auto index = (side / 2 + y) * side + side / 2 + x;
                            const float z = content.mLand->mHeights[index];
                            if ((z < 0) != allowWater)
                                continue;
                            try
                            {
                                return rules.spawn(
                                    { entry.pos[0] + x * spacing, entry.pos[1] + y * spacing, z + 48 }, cell, false, actor);
                            }
                            catch (const std::runtime_error&)
                            {
                                // There is no clear standing position near this sample.
                            }
                        }
            throw std::runtime_error("No clear spawn in exterior " + cell);
        }
    }

    WorldSession::WorldSession(ContentFingerprint fingerprint, std::uint32_t doorId, WorldIdentity identity,
        std::shared_ptr<const LuaV2::Bundle> scripts)
        : WorldSession(fingerprint, DoorState{ doorId }, std::move(identity), std::move(scripts))
    {
    }

    WorldSession::WorldSession(ContentFingerprint fingerprint, DoorState door, WorldIdentity identity,
        std::shared_ptr<const LuaV2::Bundle> scripts, std::optional<ContentFingerprint> saveFingerprint,
        std::shared_ptr<const EsmLoader::WorldContent> content)
        : PlayerRoster(std::move(identity))
        , mScripts(std::move(scripts))
        , mWorldContent(std::move(content))
        , mFingerprint(fingerprint)
        , mSaveFingerprint(saveFingerprint.value_or(fingerprint))
        , mDoor(door)
    {
    }

    void WorldSession::startObjects()
    {
        const auto* rules = mScripts ? LuaV2::sessionRules(mScripts->mRecords) : nullptr;
        if (mWorldContent && (LuaV2::sessionRules(mWorldContent->mRecords) != rules
                || (mWorldContent->mTes4 && !rules)))
            throw std::runtime_error("World and scripts use different game rules");
        if (rules && (!mWorldContent || !mWorldContent->mEntry || mWorldContent->mGeometry.empty()))
            throw std::runtime_error("Missing prepared player start or collision geometry");
        using LuaV2::Kind;
        // WorldSession can be copied before hosting. Each live server needs its own graph.
        mObjects = std::make_shared<LuaV2::World>();
        if (mWorldContent && !rules)
        {
            const auto setting = mWorldContent->mSettings.find(ESM::RefId::stringRefId("iMaxActivateDist"));
            if (setting != mWorldContent->mSettings.end() && setting->second.mValue.getType() == ESM::VT_Int)
                mObjects->mActivationDistance = static_cast<float>(setting->second.mValue.getInteger());
        }
        if (mScripts)
            mObjects->mRecords = mScripts->mRecords;
        mObjects->put({ .mId = "simulation", .mName = "Simulation" });
        const std::string cellName = mWorldContent ? mWorldContent->mCellName : "Interior";
        mCell = "cell:" + cellName;
        mStream.reset();
        mScenes.clear();
        mPreviousFeet.clear();
        mItemBounds.clear();
        mMovingBodies.clear();
        mMotionTime = 0;
        mDisabledBodies.clear();
        mPlacementOverrides.clear();
        mEnableChildren.clear();
        mLoaded.clear();
        mPinned.clear();
        mLiveCells.clear();
        mInitialItems.clear();
        mDormant.clear();
        mPortals.clear();
        mChangedPositions.clear();
        mObjects->mPhysicsCell = mCell;
        mHasPhysics = mWorldContent && !mWorldContent->mGeometry.empty();
        if (mWorldContent)
        {
            mObjects->mActorBounds = mWorldContent->mActorBounds;
            mObjects->mCollisionHalfExtents = mWorldContent->mCollisionHalfExtents;
            for (const auto& object : mWorldContent->mInventory.mPlaced)
                if (object.mStack && object.mNetworkId)
                    mInitialItems.emplace(object.mNetworkId, object.mRecord);
            registerCell(mCell, *mWorldContent);
            for (const auto& [id, region] : mWorldContent->mAdditionalCells)
                registerCell("cell:" + region.mCellName, region);
            if (mHasPhysics)
                mObjects->mCast = mObjects->mCellCasts.at(mCell);

            mObjects->mHasCell = [this](std::string_view name) { return mWorldContent->resolveCell(name).has_value(); };
            mObjects->mPlacementsForRecord = [this](std::string_view record) {
                return mWorldContent->placementsForRecord(record);
            };
            // Cache authored data only. Live and suspended state always win, including after restore.
            mObjects->mReadPlacement = [this, cache = std::map<std::uint32_t, LuaV2::ReferenceSnapshot>{}](
                                           std::uint32_t id) mutable -> std::optional<LuaV2::ReferenceSnapshot> {
                if (mInitialItems.contains(id)) // Picked up or consumed.
                    return {};
                auto it = cache.find(id);
                if (it == cache.end())
                {
                    auto result = mWorldContent->readPlacement(id);
                    if (!result)
                        return {};
                    it = cache.emplace(id, std::move(*result)).first;
                }
                auto result = it->second;
                const auto& link = result.mEnableLink;
                if (const auto change = mPlacementOverrides.find(link.mRoot ? link.mRoot : id);
                    change != mPlacementOverrides.end())
                    result.mDisabled = change->second == link.mInverted;
                return result;
            };
            mObjects->mSetPlacementEnabled
                = [this](std::uint32_t id, bool enabled) { return setPlacementEnabled(id, enabled); };
            mObjects->mResolvePlacement = [this](std::string_view key) -> LuaV2::ObjectPtr {
                if (const auto node = mObjects->find(key))
                {
                    const auto& state = node->mState;
                    return LuaV2::isA(state.mKind, "WorldObject") && mObjects->mActiveCells.contains(state.mParent)
                        ? node : nullptr;
                }
                std::uint32_t id;
                const auto [end, error] = std::from_chars(key.data(), key.data() + key.size(), id);
                if (error != std::errc{} || end != key.data() + key.size() || key != std::to_string(id))
                    return {};
                for (const auto& cell : mObjects->mActiveCells)
                    if (auto node = resolveScenery(cell, id))
                        return node;
                return {};
            };
            mObjects->mPinCell = [this](std::string_view name, bool pinned) {
                const auto resolved = mWorldContent->resolveCell(name);
                if (!resolved)
                    return false;
                const auto id = "cell:" + *resolved;
                if (!pinned)
                    return mPinned.erase(id) != 0;
                if (!loadRegion(id))
                    return false;
                mPinned.insert(id);
                return true;
            };
        }
        else
            mObjects->put({ .mId = mCell, .mKind = Kind::Cell, .mName = cellName });
        mObjects->mUpdateRegions = [this] { updateRegions(); };
        mObjects->mReplication.mInRegion = [this](const LuaV2::ObjectState& actor, std::string_view cell) {
            return actor.mParent == cell || replicationRegion(actor.mParent).contains(std::string(cell));
        };
        mObjects->mDisabledChanged = [this](const LuaV2::ObjectState& state) {
            const auto id = state.mNetworkId;
            if (id == 0 || state.mId != std::to_string(id))
                return;
            const auto flag = state.mAttributes.find("Disabled");
            const bool disabled = (flag != state.mAttributes.end() && flag->second == LuaV2::Value(true))
                || (state.mStack && !state.mParent.starts_with("cell:"));
            if (disabled)
                mDisabledBodies.insert(id);
            else
                mDisabledBodies.erase(id);

            // Adjacent exterior scenes share placements along their seams.
            for (const auto& [cell, scene] : mScenes)
                scene->setEnabled(id, !disabled);
        };
        mObjects->mHasLinkedPathPoints = [this](const LuaV2::ObjectState& state) {
            const auto scene = mScenes.find(state.mParent);
            return state.mNetworkId && state.mId == std::to_string(state.mNetworkId)
                && mObjects->mActiveCells.contains(state.mParent) && scene != mScenes.end()
                && scene->second->hasLinkedPathPoints(state.mNetworkId);
        };
        mObjects->mSetLinkedPathPoints = [this](const LuaV2::ObjectState& state, bool enabled) {
            return state.mNetworkId && state.mId == std::to_string(state.mNetworkId)
                && mObjects->mActiveCells.contains(state.mParent) && loadRegion(state.mParent)
                && mScenes.at(state.mParent)->setLinkedPathPointsEnabled(state.mNetworkId, enabled);
        };
        mObjects->mNavigation = [this](std::string_view cell, Physics::ActorBounds bounds)
            -> std::shared_ptr<const Navigation::Navigator> {
            const std::string id(cell);
            if (!loadRegion(id))
                return {};
            auto settings = mObjects->mCharacterSettings;
            const auto* region = readRegion(id);
            if (region->mLand)
            {
                // Share exterior tiles between similarly sized agents. Round up so a route
                // never assumes less clearance than the actual movement cylinder needs.
                const auto clearance = [](float size, float standard, float step) {
                    if (size <= standard && size > standard - step)
                        return standard;
                    return std::ceil(size / step) * step;
                };
                settings.mRadius = clearance(bounds.mRadius, settings.mRadius, 8);
                settings.mHeight = clearance(bounds.mHeight, settings.mHeight, 16);
            }
            else
            {
                settings.mRadius = bounds.mRadius;
                settings.mHeight = bounds.mHeight;
            }
            return mScenes.at(id)->navigation(settings);
        };
        static const LuaV2::InventoryCatalog empty;
        mInventory = std::make_shared<LuaV2::InventorySystem>(
            *mObjects, mWorldContent ? mWorldContent->mInventory : empty);
        if (mWorldContent)
        {
            applyCellPlacements(mCell, *mWorldContent);
            for (const auto& [key, region] : mWorldContent->mAdditionalCells)
                applyCellPlacements("cell:" + region.mCellName, region);
        }
        if (mHasPhysics)
        {
            mObjects->mInteractionRay = [this](const LuaV2::ObjectPtr& actor, Physics::Point from, Physics::Point to)
                -> std::optional<Physics::Hit> {
                const auto& cell = actor->mState.mParent;
                if (!loadRegion(cell))
                    return {};
                return mScenes.at(cell)->castInteraction(from, to, mObjects->collisionFilter(actor));
            };
            mInventory->mAlignPlacement = [this](LuaV2::ObjectState& item) {
                // A drop point denotes the centre of the bottom of the rendered model.
                auto& pos = item.mPosition;
                if (const auto bounds = itemBounds(item))
                {
                    const auto& center = bounds->mCenter;
                    const float cosine = std::cos(item.mRotation.mZ);
                    const float sine = std::sin(item.mRotation.mZ);
                    pos.mX -= center.mX * cosine + center.mY * sine;
                    pos.mY -= center.mY * cosine - center.mX * sine;
                    pos.mZ -= bounds->mMin.mZ;
                }
                if (item.mParent.starts_with("cell:Esm3ExteriorCell:"))
                {
                    constexpr double size = ESM::Land::REAL_SIZE;
                    const auto cell = "cell:" + ESM::RefId::esm3ExteriorCell(static_cast<int>(std::floor(pos.mX / size)),
                        static_cast<int>(std::floor(pos.mY / size))).serializeText();
                    if (cell != item.mParent && loadRegion(cell))
                        item.mParent = cell;
                }
            };
            mInventory->mInReach = [this](const auto& actor, const auto& target, const auto& focus) {
                return inReach(actor, target, focus);
            };
            mInventory->mCellLineOfSight
                = [this](const LuaV2::ObjectState& actor, LuaV2::Point a, LuaV2::Point b, std::uint32_t target) {
                      return loadRegion(actor.mParent) && mScenes.at(actor.mParent)->hasLineOfSight(
                          a, b, target, mObjects->collisionFilter(mObjects->find(actor.mId)));
                  };
        }
        mInventory->mReadItem = [this](const auto& actor, const LuaV2::InventoryRequest& request) {
            const auto id = actor->mState.mNetworkId;
            const auto player = mObjects->find("player:" + std::to_string(id));
            const auto active = mPlayers.find(id);
            if (!player || active == mPlayers.end() || player->mState.mInteraction)
                return false;

            auto state = player->mState;
            auto& page = state.mInteraction.emplace();
            page.mTarget = request.mTarget;
            page.mRevision = ++mNextPage;
            if (request.mAction == LuaV2::InventoryAction::Pickup)
                page.mOptions.emplace_back("Take");
            active->second.mReading = request;
            mObjects->put(std::move(state));
            return true;
        };
        mInventory->mUseTool = [this](const auto& actor, const auto& item) {
            const auto player = mObjects->find("player:" + std::to_string(actor->mState.mNetworkId));
            if (!player || player->mState.mInteraction || !canInteract(actor, item))
                return false;
            interact(player, item, -1);
            return player->mState.mInteraction.has_value();
        };
        mObjects->mInventorySystem = mInventory.get();
        mObjects->mMarkerContainer = [this](const auto& actor, std::string_view marker, std::string_view record,
                                         LuaV2::Destination& placement) -> LuaV2::ObjectPtr {
            if (!mWorldContent)
                return {};
            const auto closest = mWorldContent->closestMarker(
                actor->mState.mParent.substr(5), actor->mState.mPosition, marker);
            if (!closest)
                return {};
            placement = closest->mPlacement;
            if (closest->mLinkedCell.empty())
                return {};
            const auto cell = "cell:" + closest->mLinkedCell;
            if (!loadCellObjects(cell))
                return {};
            const auto recordId = "record:" + std::string(record);
            for (const auto& [key, node] : mObjects->objects())
            {
                if (node->mState.mParent != cell || node->mState.mKind != LuaV2::Kind::Container
                    || node->mState.mRecord != recordId)
                    continue;
                return node;
            }
            return {};
        };
        if (!rules)
        {
            mObjects->mActorAttributeChanged = [this](const std::string& id, std::string_view name) {
                if (mObjects->mActorBounds && (name == "Race" || name == "Scale"))
                {
                    auto state = mObjects->find(id)->mState;
                    state.mBounds = mObjects->mActorBounds(state, mObjects->mRecords.get());
                    mObjects->put(std::move(state));
                }
                if (name == "Strength" || name == "Feather" || name == "Burden")
                    mInventory->updateLoad(id);
            };
        }
        if (!rules || !rules->mInventory.empty())
        {
            mObjects->mExecuteInventory = [this](std::string_view actor, const LuaV2::InventoryRequest& input,
                                              bool privileged) { return mInventory->execute(actor, input, privileged); };
        }
        // Worlds without a content index can supply a stand-alone door.
        if (mDoor.mId && !mObjects->find(std::to_string(mDoor.mId)))
        {
            const auto position = mWorldContent ? mWorldContent->mDoorPosition : ESM::Position{};
            mObjects->put({ .mId = std::to_string(mDoor.mId),
                .mKind = Kind::Door,
                .mName = "Door",
                .mParent = mCell,
                .mPosition = { position.pos[0], position.pos[1], position.pos[2] },
                .mOpen = mDoor.mOpen,
                .mRevision = mDoor.mRevision,
                .mNetworkId = mDoor.mId,
                .mAttributes = { { "PrimaryDoor", true } } });
        }
        mObjects->mPlaySequence = [this](const LuaV2::ObjectState& target, std::string_view name, bool restart) {
            const auto* cell = readRegion(target.mParent);
            if (!cell || target.mKind != LuaV2::Kind::Activator || !mScenes.contains(target.mParent)
                || mDisabledBodies.contains(target.mNetworkId) || !target.mRigidBodies.empty()
                || target.mRevision == std::numeric_limits<std::uint32_t>::max()
                || (target.mMotion && (!restart || !target.mAttributes.contains("AnimationSequence"))))
                return false;
            if (const auto rule = cell->mMechanisms.find(target.mNetworkId);
                rule != cell->mMechanisms.end() && mScenes.at(target.mParent)->hasTrack(target.mNetworkId)
                && (name == rule->second.mSequence || name == rule->second.mReverseSequence))
            {
                const bool open = name == rule->second.mSequence;
                return target.mOpen == open || startMechanism(target, open, {});
            }
            auto state = target;
            state.mAttributes["AnimationSequence"] = std::string(name);
            const auto* clip = cell->sequence(state);
            if (!clip)
                return false;

            state.mMotion = Physics::KinematicMotion{ 0.f, 1.f, clip->mSeconds, mMotionTime };
            ++state.mRevision;
            mMovingBodies[state.mId] = {};
            const auto object = mObjects->put(std::move(state));
            mObjects->setAttribute(object, "AnimationSequence", std::string(name), true);
            mObjects->mSimulationDirty = true;
            mObjects->activated(target, {}, std::string(name), target.mPosition);
            return true;
        };
        mObjects->setDoorWriter([this](const LuaV2::ObjectState& object, bool open) {
            if (object.mKind == Kind::Activator)
            {
                if (!startMechanism(object, open, {}))
                    throw std::runtime_error("Unavailable mechanism");
                return;
            }
            if (object.mAttributes.contains("Teleport") || object.mRevision == std::numeric_limits<std::uint32_t>::max())
                throw std::runtime_error("Unavailable door");
            setDoorOpen(object, open);
        });
    }

    void WorldSession::setExteriorRadius(unsigned radius)
    {
        if (radius > 4)
            throw std::invalid_argument("Exterior radius must be between 0 and 4");
        mExteriorRadius = static_cast<int>(radius);
    }

    void WorldSession::registerCell(const std::string& id, const EsmLoader::CellContent& cell)
    {
        mLiveCells.insert(id);
        const auto node = mObjects->put({ .mId = id, .mKind = LuaV2::Kind::Cell, .mName = cell.mCellName });
        node->mState.mAttributes = cell.mEnvironment;
        if (cell.mWaterLevel)
        {
            // A streamed cell may be registered before its collision scene is built.
            for (const auto* key : { "HumanoidHeight", "BeastHeight" })
                if (const auto it = mWorldContent->mEnvironment.find(key); it != mWorldContent->mEnvironment.end())
                    node->mState.mAttributes[key] = it->second;
            mObjects->setAttribute(node, "WaterLevel", static_cast<double>(*cell.mWaterLevel), true);
        }
        mPortals.insert(cell.mPortals.begin(), cell.mPortals.end());
        for (const auto& [key, activator] : cell.mActivators)
            mObjects->put(activator);
        for (const auto& [key, record] : cell.mDoorRecords)
            if (!mObjects->find(key))
                mObjects->put(record);
        for (const auto& [key, door] : cell.mDoors)
        {
            auto placed = mObjects->put(door);
            if (key == mDoor.mId)
            {
                placed->mState.mOpen = mDoor.mOpen;
                placed->mState.mRevision = mDoor.mRevision;
                placed->mState.mAttributes["PrimaryDoor"] = true;
            }
        }
        if (mHasPhysics)
        {
            // Cell.Physics handles remain valid across eviction of the physics scene.
            mObjects->mCellCasts[id] = [this, id](const Physics::Query& query) -> std::optional<Physics::Hit> {
                if (!loadRegion(id))
                    return {};
                return mScenes.at(id)->cast(query);
            };
        }
    }

    const EsmLoader::CellContent* WorldSession::readRegion(const std::string& id)
    {
        if (!mWorldContent || !id.starts_with("cell:"))
            return nullptr;
        if (id == mCell)
            return mWorldContent.get();
        if (const auto cached = mLoaded.find(id); cached != mLoaded.end())
            return cached->second.get();

        const auto name = id.substr(5);
        const auto key = name.starts_with("Esm3ExteriorCell:") ? ESM::RefId::deserializeText(name)
                                                              : ESM::RefId::stringRefId(name);
        if (const auto it = mWorldContent->mAdditionalCells.find(key); it != mWorldContent->mAdditionalCells.end())
            return &it->second;
        if (!mWorldContent->mIndex || !mWorldContent->resolveCell(name))
            return nullptr;

        auto cell = std::make_shared<EsmLoader::CellContent>(mWorldContent->readCell(name));
        return mLoaded.emplace(id, std::move(cell)).first->second.get();
    }

    LuaV2::ObjectPtr WorldSession::resolveScenery(const std::string& cell, std::uint32_t id)
    {
        if (!mObjects->mRecords || !mLiveCells.contains(cell) || mInitialItems.contains(id))
            return {};
        if (const auto* region = readRegion(cell))
            if (auto state = region->scenery(id, *mObjects->mRecords))
                return mObjects->put(std::move(*state));
        return {};
    }

    void WorldSession::applyPlacement(std::uint32_t id, const std::string& cell, bool enabled)
    {
        const auto key = std::to_string(id);
        auto node = mObjects->find(key);
        if (!node)
        {
            if (const auto it = mObjects->mDormantReferences.find(key); it != mObjects->mDormantReferences.end())
            {
                if (const auto saved = it->second.lock())
                {
                    auto& state = saved->mState;
                    if (enabled)
                        state.mAttributes.erase("Disabled");
                    else
                        state.mAttributes["Disabled"] = true;
                    mObjects->mDisabledChanged(state);
                }
                return;
            }
            // No streaming for an unseen cell. Only promote scenery in resident cells.
            if (!enabled && mLiveCells.contains(cell))
                node = resolveScenery(cell, id);
        }
        if (node && node->mState.mParent.starts_with("cell:"))
        {
            const auto flag = node->mState.mAttributes.find("Disabled");
            const bool disabled = flag != node->mState.mAttributes.end() && flag->second == LuaV2::Value(true);
            if (disabled == enabled)
                mObjects->setAttribute(node, "Disabled", enabled ? std::nullopt : std::optional<LuaV2::Value>(true), true);
            else if (mDisabledBodies.contains(id) != disabled)
                mObjects->mDisabledChanged(node->mState); // Restore can replace attributes directly.
        }
    }

    bool WorldSession::setPlacementEnabled(std::uint32_t id, bool enabled)
    {
        if (!mWorldContent || !id || mObjects->mEvaluating)
            return false;
        // Loose items leave the snapshot index when their inventory is instantiated.
        const auto ref = mInitialItems.contains(id) ? mWorldContent->readPlacement(id) : mObjects->mReadPlacement(id);
        // Linked children follow their root, including across cell boundaries.
        if (!ref || ref->mEnableLink.mRoot)
            return false;
        const auto previous = mPlacementOverrides.find(id);
        if (previous == mPlacementOverrides.end() || previous->second != enabled)
        {
            mPlacementOverrides[id] = enabled;
            mObjects->mSimulationDirty = true;
        }
        applyPlacement(id, ref->mCell, enabled);
        if (const auto it = mEnableChildren.find(id); it != mEnableChildren.end())
            for (const auto& [child, link] : it->second)
                applyPlacement(child, link.first, enabled != link.second);
        return true;
    }

    void WorldSession::applyCellPlacements(const std::string& id, const EsmLoader::CellContent& cell)
    {
        for (const auto& [child, link] : cell.mEnableLinks)
        {
            if (link.mRoot)
                mEnableChildren[link.mRoot][child] = { id, link.mInverted };
            const auto it = mPlacementOverrides.find(link.mRoot ? link.mRoot : child);
            applyPlacement(child, id, it == mPlacementOverrides.end() ? !link.mDisabled : it->second != link.mInverted);
        }
        if (mPlacementOverrides.empty())
            return;
        // A placed stack may have been picked up or consumed. Only update existing world nodes.
        for (const auto& state : cell.mObjects)
            if (state.mStack)
                if (const auto it = mPlacementOverrides.find(state.mNetworkId); it != mPlacementOverrides.end())
                    applyPlacement(it->first, id, it->second);
        for (const auto& [placement, enabled] : mPlacementOverrides)
            if (!cell.mEnableLinks.contains(placement) && !mInitialItems.contains(placement))
                if (const auto ref = mObjects->mReadPlacement(placement); ref && ref->mCell == id)
                    applyPlacement(placement, id, enabled);
    }

    bool WorldSession::loadCellObjects(const std::string& id)
    {
        Misc::StreamingProfile profile("server.objects", id);
        if (auto snapshot = mDormant.extract(id))
        {
            for (const auto& old : snapshot.mapped())
            {
                mObjects->mDormantReferences.erase(old->mState.mId);
                const auto node = mObjects->put(old->mState);
                node->mPrivate = old->mPrivate;
                node->mMechanics = old->mMechanics;
            }
            mLiveCells.insert(id);
            if (!mPlacementOverrides.empty())
                if (const auto* cell = readRegion(id))
                    applyCellPlacements(id, *cell);
            return true;
        }
        if (const auto node = mObjects->find(id))
            return node->mState.mKind == LuaV2::Kind::Cell;
        const auto* cell = readRegion(id);
        if (!cell)
            return false;

        registerCell(id, *cell);
        for (const auto& object : cell->mObjects)
        {
            if (object.mStack && object.mNetworkId)
                mInitialItems.emplace(object.mNetworkId, object.mRecord);
            mInventory->place(object);
        }
        applyCellPlacements(id, *cell);
        mObjects->mSimulationDirty = true;
        mObjects->mInventoryDirty = true;
        return true;
    }

    void WorldSession::suspendCell(const std::string& id)
    {
        Misc::StreamingProfile profile("server.suspend");
        // Preserve the cell handle itself, including weather and Cell.Physics.
        auto& snapshot = mDormant[id];
        for (const auto& [key, node] : mObjects->objects())
        {
            const auto& state = node->mState;
            if (state.mKind == LuaV2::Kind::Actor || (state.mKind == LuaV2::Kind::Door && state.mNetworkId == mDoor.mId))
                continue;

            auto parent = mObjects->find(state.mParent);
            if (parent && parent->mState.mKind == LuaV2::Kind::Inventory)
                parent = mObjects->find(parent->mState.mParent);
            if (!parent || parent->mState.mKind == LuaV2::Kind::Actor)
                continue;
            if (state.mParent == id || parent->mState.mParent == id)
                snapshot.push_back(node);
        }
        for (const auto& node : snapshot)
        {
            auto& state = node->mState;
            // Dormant parts retain the destination of the server-owned transition.
            if (state.mKind == LuaV2::Kind::Activator && state.mMotion)
            {
                state.mMotion.reset();
                mMovingBodies.erase(state.mId);
                for (const auto& [cell, scene] : mScenes)
                    if (scene->hasTrack(state.mNetworkId))
                    {
                        const auto* content = readRegion(state.mParent);
                        const auto* clip = content ? content->sequence(state) : nullptr;
                        scene->setProgress(state.mNetworkId, float(clip || state.mOpen), false,
                            clip && clip->mTrack ? &clip->mTrack : nullptr);
                    }
            }
            if (const auto it = mMovingBodies.find(state.mId); it != mMovingBodies.end())
            {
                for (const auto& [cell, scene] : mScenes)
                    scene->setTransform(state.mNetworkId, state.mOpen ? it->second.mOpen : it->second.mClosed);
                state.mMotion.reset();
                mMovingBodies.erase(it);
            }
            mObjects->mDormantReferences[state.mId] = node;
            mObjects->remove(state.mId);
        }
    }

    std::set<std::string> WorldSession::neighbors(const std::string& id, int radius) const
    {
        std::set<std::string> result{ id };
        if (!mWorldContent || !mWorldContent->mIndex || !id.starts_with("cell:Esm3ExteriorCell:"))
            return result;

        const auto key = ESM::RefId::deserializeText(id.substr(5));
        const auto* grid = key.getIf<ESM::ESM3ExteriorCellRefId>();
        if (!grid)
            return result;
        for (int x = -radius; x <= radius; ++x)
            for (int y = -radius; y <= radius; ++y)
            {
                const auto column = std::int64_t(grid->getX()) + x;
                const auto row = std::int64_t(grid->getY()) + y;
                if (std::in_range<int>(column) && std::in_range<int>(row))
                    result.insert("cell:" + ESM::RefId::esm3ExteriorCell(int(column), int(row)).serializeText());
            }
        return result;
    }

    const EsmLoader::CellContent* WorldSession::loadGeometry(const std::string& id)
    {
        Misc::StreamingProfile profile("server.geometry", id);
        const auto* cell = readRegion(id);
        if (cell && cell->mGeometry.empty() && mLoaded.contains(id) && mWorldContent->mLoadCollision)
            mWorldContent->mLoadCollision(*mLoaded.at(id));
        return cell;
    }

    bool WorldSession::loadRegion(const std::string& id)
    {
        Misc::StreamingProfile profile("server.physics", id);
        if (mScenes.contains(id))
            return true;
        if (!mHasPhysics)
            return false;
        try
        {
            auto prepared = mStream ? mStream->take(id) : PreparedRegion{};
            if (!prepared.mScene)
            {
                prepared = prepareRegion(id, neighbors(id, 1), [this](const auto& key) { return loadGeometry(key); },
                    mWorldContent->mLoadInteractionMesh, mObjects->mDynamics);
            }
            else
                Log(Debug::Verbose) << "Adopting prepared physics region " << id;
            if (!prepared.mScene || !loadCellObjects(id))
                return false;

            auto& scene = prepared.mScene;
            const auto& geometry = prepared.mGeometry;
            for (const auto& door : prepared.mDoors)
            {
                const auto node = mObjects->find(std::to_string(door.mId));
                if (node && node->mState.mMotion)
                {
                    scene->setTransform(door.mId, Physics::interpolate(
                        door.mClosed, door.mOpen, node->mState.mMotion->sample(mMotionTime)));
                    continue;
                }
                bool open = node && node->mState.mOpen;
                if (const auto it = mDormant.find(door.mCell); !node && it != mDormant.end())
                    open = std::ranges::any_of(it->second, [&](const auto& old) {
                        return old->mState.mNetworkId == door.mId && old->mState.mOpen;
                    });
                if (open)
                    scene->setTransform(door.mId, door.mOpen);
            }
            for (const auto& body : geometry)
                if (body.mTrack)
                {
                    const auto node = mObjects->find(std::to_string(body.mId));
                    if (node)
                    {
                        const auto& state = node->mState;
                        const auto* content = readRegion(state.mParent);
                        const auto* clip = content ? content->sequence(state) : nullptr;
                        const float progress = state.mMotion ? state.mMotion->sample(mMotionTime) : float(clip || state.mOpen);
                        auto parts = scene->setProgress(body.mId, progress, !clip && !state.mOpen,
                            clip && clip->mTrack ? &clip->mTrack : nullptr);
                        if (clip && !state.mMotion && node->mPrivate.contains("ReleaseAfterSequence"))
                        {
                            for (auto& part : parts)
                                part.mAwake = true;
                            if (scene->releaseParts(body.mId, parts) && state.mRigidBodies.empty())
                                node->mState.mRigidBodies = std::move(parts);
                        }
                    }
                }
            for (const auto& [placement, poses] : scene->rigidPoses())
            {
                auto node = mObjects->find(std::to_string(placement));
                if (mInitialItems.contains(placement) && (!node || node->mState.mParent != id))
                {
                    scene->setEnabled(placement, false);
                    continue;
                }
                if (!node)
                    node = resolveScenery(id, placement);
                if (!node)
                    throw std::runtime_error("Missing simulated placement " + std::to_string(placement));
                if (!node->mState.mRigidBodies.empty())
                    scene->setRigidPoses(placement, node->mState.mRigidBodies);
            }
            for (const auto& body : geometry)
                if (mDisabledBodies.contains(body.mId))
                    scene->setEnabled(body.mId, false);
            mScenes.emplace(id, std::move(scene));
            return true;
        }
        catch (const std::exception& e)
        {
            Log(Debug::Error) << "Failed to stream " << id << ": " << e.what();
            return false;
        }
    }

    void WorldSession::predictRegions(
        const ActorState& actor, const std::string& center, double x, double y, double size)
    {
        const int column = static_cast<int>(std::floor(actor.mX / size));
        const int row = static_cast<int>(std::floor(actor.mY / size));
        const int dx = (x >= (column + 1) * size) - (x < column * size);
        const int dy = (y >= (row + 1) * size) - (y < row * size);
        if (!mStream && (dx || dy))
            mStream = std::make_shared<RegionStream>(mWorldContent);
        if (!mStream || !mStream->changed(actor.mId, center, dx, dy))
            return;

        std::vector<RegionStream::Request> requests;
        const auto add = [&](int i, int j) {
            auto region = "cell:" + ESM::RefId::esm3ExteriorCell(column + i, row + j).serializeText();
            if (!mScenes.contains(region))
                requests.push_back({ region, neighbors(region, 1) });
        };
        // Prioritize the crossing, then the incoming replication strip. NPCs there can
        // require collision on their first tick even when the player is still far away.
        add(dx, dy);
        const int edge = mExteriorRadius + 1;
        for (int i = 0; i <= mExteriorRadius; ++i)
        {
            if (dx)
            {
                add(dx * edge, i);
                if (i)
                    add(dx * edge, -i);
            }
            if (dy)
            {
                add(i, dy * edge);
                if (i)
                    add(-i, dy * edge);
            }
        }
        if (dx && dy)
            add(dx * edge, dy * edge);
        mStream->request(std::move(requests));
    }

    void WorldSession::updateRegions()
    {
        Misc::StreamingProfile profile("server.regions");
        if (mStream)
            mStream->prune([&](ActorId actor) { return mPlayers.contains(actor); });
        auto centers = mPinned;
        for (const auto& [id, player] : mPlayers)
        {
            const auto& cell = mIdentity.mPositions.at(player.mCharacter).mCell;
            if (!cell.empty())
                centers.insert(cell);
        }

        auto& active = mObjects->mActiveCells;
        active.clear();
        std::set<std::string> resident;
        for (const auto& center : centers)
        {
            for (const auto& id : neighbors(center, std::max(1, mExteriorRadius)))
                resident.insert(id);
            for (const auto& id : replicationRegion(center))
                if (loadCellObjects(id))
                    active.insert(id);
        }

        if (mObjects->mPlaceActors)
        {
            Misc::StreamingProfile placement("server.actors");
            mObjects->mPlaceActors();
        }

        // Followers transfer during the next simulation step, after active cells are updated.
        if (mWorldContent && mWorldContent->mIndex)
        {
            std::erase_if(mLiveCells, [&](const auto& id) {
                if (active.contains(id) || std::ranges::any_of(mObjects->mCrossings, [&](const auto& crossing) {
                        return crossing.mOrigin && crossing.mOrigin->mState.mId == id;
                    }))
                    return false;
                suspendCell(id);
                return true;
            });
        }
        std::erase_if(mScenes, [&](const auto& entry) { return !active.contains(entry.first); });
        std::erase_if(mLoaded, [&](const auto& entry) { return !resident.contains(entry.first); });
    }

    void WorldSession::prepareSpawn(const LuaV2::MovementService& rules)
    {
        if (!mHasPhysics)
            return;
        mObjects->mTriggerOverlap = [this](const std::string& cell, const Physics::Query& query) {
            const auto* region = loadGeometry(cell);
            return region && region->mTriggers && region->mTriggers->cast(query).has_value();
        };
        mObjects->mMarkerPlacement = [this](std::string_view cell, std::string_view marker) {
            return mWorldContent->markerPlacement(cell, marker);
        };
        mObjects->mTravel
            = [this, &rules](const auto& actor, const auto& destination) { return travel(actor, destination, rules); };
        const auto spawn = findCellSpawn(*mWorldContent, mCell, rules);
        const auto coordinate = [](float value) {
            if (!(std::abs(value) <= positionLimit))
                throw std::runtime_error("Invalid spawn position");
            return static_cast<std::int32_t>(value);
        };
        mSpawn = { coordinate(spawn.mX), coordinate(spawn.mY), coordinate(spawn.mZ), mCell };
        if (LuaV2::sessionRules(mObjects->mRecords))
        {
            const auto& entry = *mWorldContent->mEntry;
            mSpawn.mYaw = std::remainder(entry.rot[2], 2 * std::numbers::pi_v<float>);
            mSpawn.mPitch = entry.rot[0];
        }
    }

    bool WorldSession::startMechanism(const LuaV2::ObjectState& target, bool open, const std::string& actor)
    {
        const auto* cell = readRegion(target.mParent);
        const auto scene = mScenes.find(target.mParent);
        if (!cell || scene == mScenes.end() || !cell->mMechanisms.contains(target.mNetworkId))
            return false;
        const auto& rule = cell->mMechanisms.at(target.mNetworkId);
        const auto ready = [&](const LuaV2::ObjectState& state) {
            return state.mParent == target.mParent && state.mKind == LuaV2::Kind::Activator
                && scene->second->hasTrack(state.mNetworkId) && !state.mMotion && state.mOpen != open
                && state.mRevision != std::numeric_limits<std::uint32_t>::max()
                && !mDisabledBodies.contains(state.mNetworkId);
        };
        if (!ready(target))
            return false;
        LuaV2::ObjectPtr linked;
        if (!rule.mLinked.empty())
        {
            for (const auto& [id, definition] : cell->mActivators)
                if (definition.mAttributes.at("ReferenceId") == LuaV2::Value(rule.mLinked))
                    linked = mObjects->find(definition.mId);
            if (!linked || linked->mState.mId == target.mId || !ready(linked->mState))
                return false;
        }

        // Validate the complete pair before publishing either change. One clock
        // drives both references, including obstruction pauses and snapshot rebasing.
        const float duration = !open && rule.mReverseSeconds > 0 ? rule.mReverseSeconds : rule.mSeconds;
        const Physics::KinematicMotion motion{ float(!open), float(open), duration, mMotionTime };
        const auto start = [&](LuaV2::ObjectState state) {
            if (state.mAttributes.contains("AnimationSequence"))
                mObjects->setAttribute(mObjects->find(state.mId), "AnimationSequence", std::nullopt, true);
            state.mOpen = open;
            state.mMotion = motion;
            ++state.mRevision;
            mObjects->put(std::move(state));
        };
        auto& moving = mMovingBodies[target.mId];
        if (linked)
        {
            moving.mLinked = linked->mState.mId;
            start(linked->mState);
        }
        start(target);
        mObjects->mSimulationDirty = true;
        mObjects->activated(target, actor, open ? "Open" : "Close", target.mPosition);
        return true;
    }

    void WorldSession::setDoorOpen(const LuaV2::ObjectState& door, bool open, std::string actor)
    {
        const auto id = door.mNetworkId;
        auto [it, inserted] = mMovingBodies.try_emplace(door.mId);
        if (inserted && mHasPhysics)
        {
            const auto* cell = loadGeometry(door.mParent);
            if (cell && cell->mOpenDoors.contains(id))
            {
                const auto body = std::ranges::find(cell->mGeometry, id, &Physics::Body::mId);
                if (body != cell->mGeometry.end())
                    it->second = { body->mTransform, cell->mOpenDoors.at(id) };
            }
        }

        auto state = door;
        const float from = door.mMotion ? door.mMotion->sample(mMotionTime) : (door.mOpen ? 1.f : 0.f);
        state.mMotion = Physics::KinematicMotion{ from, open ? 1.f : 0.f, mObjects->mDoorSwingSeconds, mMotionTime };
        if (const auto* cell = readRegion(door.mParent))
        {
            const auto rule = cell->mMechanisms.find(id);
            if (rule != cell->mMechanisms.end() && rule->second.mSeconds > 0)
            {
                const auto& clip = rule->second;
                const float seconds = !open && clip.mReverseSeconds > 0 ? clip.mReverseSeconds : clip.mSeconds;
                state.mMotion = Physics::KinematicMotion{ from, float(open), seconds, mMotionTime };
            }
        }
        state.mOpen = open;
        ++state.mRevision;
        if (id == mDoor.mId)
            mDoor = { id, state.mRevision, open };
        mObjects->put(std::move(state));
        mObjects->mSimulationDirty = true;
        mObjects->activated(door, std::move(actor), open ? "Open" : "Close", door.mPosition);
    }

    namespace
    {
        void startRagdoll(Physics::Scene& scene, const EsmLoader::WorldContent& content, LuaV2::Node& actor)
        {
            const auto model = actor.mPrivate.find("RagdollModel");
            const auto* path = model == actor.mPrivate.end() ? nullptr : std::get_if<std::string>(&model->second);
            if (!path || actor.mPrivate.contains("RagdollUnavailable"))
                return;

            const auto& state = actor.mState;
            Physics::Body body{ state.mNetworkId, content.mLoadRagdoll(*path), {} };
            body.mTransform.mPosition = state.mPosition;
            body.mTransform.mRotation[2] = std::sin(-0.5f * state.mRotation.mZ);
            body.mTransform.mRotation[3] = std::cos(-0.5f * state.mRotation.mZ);
            if (const auto it = actor.mPrivate.find("RagdollScale"); it != actor.mPrivate.end())
                if (const auto* scale = std::get_if<double>(&it->second))
                    body.mScale = static_cast<float>(*scale);
            try
            {
                if (scene.addRagdoll(body, state.mRigidBodies))
                    return;
            }
            catch (const std::exception& error)
            {
                Log(Debug::Warning) << "Cannot simulate " << *path << ": " << error.what();
            }
            actor.mPrivate["RagdollUnavailable"] = true;
        }
    }

    void WorldSession::stepDynamics(double seconds)
    {
        if (!mObjects->mDynamics || seconds <= 0)
            return;
        decltype(mPreviousFeet) next;
        for (const auto& [cell, scene] : mScenes)
        {
            std::vector<Physics::Pusher> actors;
            for (const auto& [key, actor] : mObjects->actors())
            {
                const auto& state = actor->mState;
                if (state.mParent != cell)
                    continue;
                if (mWorldContent && mWorldContent->mLoadRagdoll && state.mNetworkId
                    && (state.mKind == LuaV2::Kind::NPC || state.mKind == LuaV2::Kind::Creature))
                {
                    if (!state.mRigidBodies.empty() && LuaV2::isSolidActor(state))
                    {
                        scene->removeRagdoll(state.mNetworkId);
                        auto live = state;
                        live.mRigidBodies.clear();
                        ++live.mRevision;
                        mObjects->put(std::move(live));
                        continue;
                    }
                    if (state.mAttributes.contains("Dead") && !mDisabledBodies.contains(state.mNetworkId)
                        && !scene->rigidPoses().contains(state.mNetworkId))
                        startRagdoll(*scene, *mWorldContent, *actor);
                }
                if (!LuaV2::isSolidActor(state))
                    continue;
                const auto old = mPreviousFeet.find(state.mId);
                const auto previous
                    = old == mPreviousFeet.end() || old->second.first != cell ? state.mPosition : old->second.second;
                actors.push_back({ { state.mPosition, state.mBounds }, previous });
                next.emplace(state.mId, std::pair(cell, state.mPosition));
            }
            {
                Misc::Performance::Timer timer(&Misc::Performance::Cpu::mPhysics);
                scene->simulate(static_cast<float>(seconds), actors);
            }
            for (const auto& [placement, poses] : scene->rigidPoses())
            {
                const auto node = mObjects->find(std::to_string(placement));
                if (!node || node->mState.mParent != cell || node->mState.mRigidBodies == poses || mDisabledBodies.contains(placement))
                    continue;
                auto state = node->mState;
                state.mRigidBodies = poses;
                if (!scene->articulated(placement))
                {
                    const auto& pose = poses.front().mPose;
                    state.mPosition = pose.mPosition;
                    const auto& q = pose.mRotation;
                    const auto angles = glm::eulerAngles(glm::conjugate(glm::quat(q[3], q[0], q[1], q[2])));
                    state.mRotation = { angles.x, angles.y, angles.z };
                }
                ++state.mRevision;
                mObjects->put(std::move(state));
                mObjects->mSimulationDirty = true;
            }
        }
        mPreviousFeet = std::move(next);
    }

    void WorldSession::stepKinematics(double seconds)
    {
        if (seconds <= 0 || mMovingBodies.empty())
            return;

        const double previous = mMotionTime;
        mMotionTime += seconds;
        std::vector<LuaV2::ObjectPtr> actors;
        for (const auto& [id, node] : mObjects->actors())
            if (LuaV2::isSolidActor(node->mState))
                actors.push_back(node);

        std::erase_if(mMovingBodies, [&](const auto& entry) {
            const auto object = mObjects->find(entry.first);
            if (!object || !object->mState.mMotion)
                return true;

            auto& state = object->mState;
            auto& motion = *state.mMotion;
            const auto& body = entry.second;
            const auto scene = mScenes.find(state.mParent);
            if (state.mAttributes.contains("AnimationSequence"))
            {
                const auto* cell = readRegion(state.mParent);
                const auto* clip = cell ? cell->sequence(state) : nullptr;
                const float progress = motion.sample(mMotionTime);
                if (clip && clip->mTrack)
                    for (const auto& [id, physics] : mScenes)
                        if (physics->hasTrack(state.mNetworkId))
                        {
                            auto parts = physics->setProgress(state.mNetworkId, progress, false, &clip->mTrack);
                            if (progress >= 1.f && object->mPrivate.contains("ReleaseAfterSequence"))
                            {
                                for (auto& part : parts)
                                    part.mAwake = true;
                                if (physics->releaseParts(state.mNetworkId, parts) && id == state.mParent)
                                    state.mRigidBodies = std::move(parts);
                            }
                        }
                if (clip && progress < 1.f)
                    return false;
                state.mMotion.reset();
                mObjects->refresh(state.mId);
                return true;
            }
            const auto linked = body.mLinked.empty() ? nullptr : mObjects->find(body.mLinked);
            const auto blocked = [&](float progress) {
                if (scene == mScenes.end())
                    return false;
                for (const auto& actor : actors)
                {
                    const auto& other = actor->mState;
                    if (!LuaV2::sharesSpace(state.mParent, other.mParent))
                        continue;
                    const Physics::Occupant occupant{ other.mPosition, other.mBounds };
                    const auto hits = [&](const LuaV2::ObjectPtr& node) {
                        const auto id = node->mState.mNetworkId;
                        return scene->second->hasTrack(id)
                            ? scene->second->overlapsAt(id, progress, occupant, !state.mOpen)
                            : scene->second->overlaps(
                                id, Physics::interpolate(body.mClosed, body.mOpen, progress), occupant);
                    };
                    if ((hits(object) && mObjects->mReplication.interacts(actor, object))
                        || (linked && hits(linked) && mObjects->mReplication.interacts(actor, linked)))
                        return true;
                }
                return false;
            };

            // Retry a blocked track from rest. Never catch up through the obstruction.
            auto trial = motion;
            if (trial.mPaused)
            {
                trial.mStart = previous;
                trial.mPaused = false;
            }
            const float from = trial.sample(previous);
            const float to = trial.sample(mMotionTime);
            const int steps = std::max(1, static_cast<int>(std::ceil(std::abs(to - from) * 40)));
            float progress = from;
            for (int i = 1; i <= steps; ++i)
            {
                const float next = std::lerp(from, to, static_cast<float>(i) / steps);
                if (blocked(next))
                    break;
                progress = next;
            }

            const bool settled = progress == trial.mTo;
            if (progress != from || settled)
            {
                const auto pose = Physics::interpolate(body.mClosed, body.mOpen, progress);
                for (const auto& [cell, physics] : mScenes)
                {
                    if (physics->hasTrack(state.mNetworkId))
                        physics->setProgress(state.mNetworkId, progress, !state.mOpen);
                    else
                        physics->setTransform(state.mNetworkId, pose, settled);
                    if (linked && physics->hasTrack(linked->mState.mNetworkId))
                        physics->setProgress(linked->mState.mNetworkId, progress);
                }
            }

            // Replicate transitions only. Normal ticks only change the physics scene.
            if (settled)
            {
                state.mMotion.reset();
                mObjects->refresh(state.mId);
            }
            else if (progress != to)
            {
                if (!motion.mPaused || progress != from)
                {
                    motion = { progress, trial.mTo, trial.mSecondsPerUnit, mMotionTime, true };
                    mObjects->refresh(state.mId);
                }
            }
            else if (motion.mPaused)
            {
                motion = trial;
                mObjects->refresh(state.mId);
            }
            if (linked && linked->mState.mMotion != state.mMotion)
            {
                linked->mState.mMotion = state.mMotion;
                mObjects->refresh(linked->mState.mId);
            }
            return settled;
        });
    }

    void WorldSession::addPlayerInventory(ActorId actor, bool initialize)
    {
        mInventory->addActor("actor:" + std::to_string(actor), mWorldContent ? mWorldContent->mPlayerRecord : "record:player",
            initialize && !LuaV2::sessionRules(mObjects->mRecords));
    }

    void WorldSession::addPlayer(const ActivePlayer& player, bool initializeInventory)
    {
        const auto& roster = characters(player.mAccount);
        const auto& name = std::ranges::find(roster, player.mCharacter, &Character::mId)->mName;
        const auto id = std::to_string(player.mActor.mId);
        auto& location = mIdentity.mPositions.at(player.mCharacter).mCell;
        if (location.empty())
            location = mCell;
        if (mHasPhysics && !loadRegion(location))
            throw std::runtime_error("Could not load player location " + location);
        updateActor(player.mActor, name);
        if (mWorldContent)
        {
            const auto actor = mObjects->find("actor:" + id);
            for (const auto& [key, value] : mWorldContent->mPlayerAttributes)
                mObjects->setAttribute(actor, key, value, true);
        }
        addPlayerInventory(player.mActor.mId, initializeInventory);
        mObjects->addPlayer("player:" + id, player.mCharacter.toString(), "actor:" + id, name);
        if (mIdentity.mPositions.at(player.mCharacter).mThirdPerson)
        {
            const auto actor = mObjects->find("actor:" + id);
            mObjects->mReplication.setAttributeScope(actor, "InitialThirdPerson", LuaV2::ReplicationScope::Owner);
            mObjects->setAttribute(actor, "InitialThirdPerson", true, true);
        }
    }

    bool WorldSession::travel(
        const LuaV2::ObjectPtr& actor, const LuaV2::Destination& destination, const LuaV2::MovementService& rules)
    {
        const auto it = mPlayers.find(actor->mState.mNetworkId);
        if (!mWorldContent || it == mPlayers.end() || !std::isfinite(destination.mYaw))
            return false;
        const auto name = mWorldContent->resolveCell(destination.mCell);
        if (!name || !loadRegion("cell:" + *name))
            return false;
        const auto scene = mScenes.find("cell:" + *name);

        LuaV2::Point spawn;
        try
        {
            if (destination.mUseCellEntry)
            {
                const auto* content = readRegion(scene->first);
                if (!content)
                    return false;
                spawn = findCellSpawn(*content, scene->first, rules, actor->mState.mId);
            }
            else
                spawn = rules.spawn(destination.mPosition, scene->first, destination.mTryAnchor, actor->mState.mId);
        }
        catch (const std::exception&)
        {
            return false;
        }
        for (float v : { spawn.mX, spawn.mY, spawn.mZ })
            if (!(std::abs(v) <= positionLimit))
                return false;

        auto& player = it->second;
        auto& state = player.mActor;
        state.mX = static_cast<int>(std::round(spawn.mX));
        state.mY = static_cast<int>(std::round(spawn.mY));
        state.mZ = static_cast<int>(std::round(spawn.mZ));
        ++state.mTravelSequence;
        mPreviousFeet.erase(actor->mState.mId);
        // Content can use a full turn. The client echoes this heading in its first
        // movement packet after travel, where yaw must be in [-pi, pi].
        state.mYaw = std::remainder(destination.mYaw, 2 * std::numbers::pi_v<float>);
        state.mPitch = 0;
        state.mInertia = {};
        state.mRecovery = {};
        state.mGrounded = true;
        player.mRemainder = {};
        if (actor->mState.mParent != scene->first)
            mObjects->mCrossings.push_back({ actor, mObjects->find(actor->mState.mParent), actor->mState.mPosition });
        auto& saved = mIdentity.mPositions.at(player.mCharacter);
        saved = { state.mX, state.mY, state.mZ, scene->first, state.mYaw, state.mPitch, saved.mThirdPerson };
        updateActor(state, actor->mState.mName);
        mChangedPositions.insert(player.mCharacter);
        // Commit travel-related simulation changes with the destination and any fare.
        mObjects->mSimulationDirty = true;
        mInventory->checkAccess();
        return true;
    }

    void WorldSession::updateActor(const ActorState& actor, std::string name)
    {
        // Saved coordinates remain integral. A correction must start at the same sub-unit
        // position the server will use for its next collision test.
        const auto& remainder = mPlayers.at(actor.mId).mRemainder;
        const auto position = mHasPhysics ? Physics::Point{ static_cast<float>(actor.mX + remainder.mX),
            static_cast<float>(actor.mY + remainder.mY), static_cast<float>(actor.mZ + remainder.mZ) }
                                     : Physics::Point{ static_cast<float>(actor.mX), static_cast<float>(actor.mY),
                                           static_cast<float>(actor.mZ) };
        const auto* records = mWorldContent ? &mWorldContent->mInventory.mRecords : nullptr;
        const auto* player = records && records->contains(mWorldContent->mPlayerRecord)
            ? &records->at(mWorldContent->mPlayerRecord) : nullptr;
        const auto previous = mObjects->find("actor:" + std::to_string(actor.mId));
        mObjects->put({ .mId = "actor:" + std::to_string(actor.mId),
            .mKind = LuaV2::Kind::Actor,
            .mName = std::move(name),
            .mParent = mIdentity.mPositions.at(mPlayers.at(actor.mId).mCharacter).mCell,
            .mRecord = player ? player->mRecord
                              : LuaV2::sessionRules(mObjects->mRecords) ? mWorldContent->mPlayerRecord : std::string{},
            .mPosition = position,
            .mRotation = { actor.mPitch, 0, actor.mYaw },
            .mRevision = actor.mMovementSequence,
            .mNetworkId = actor.mId,
            .mTravelSequence = actor.mTravelSequence,
            .mInertia = actor.mInertia,
            .mRecovery = actor.mRecovery,
            .mGrounded = actor.mGrounded,
            .mBounds = previous ? previous->mState.mBounds
                                : Physics::ActorBounds{ mObjects->mCharacterSettings.mRadius, mObjects->mCharacterSettings.mHeight },
            .mMorrowind = previous ? previous->mState.mMorrowind : player ? player->mMorrowind : std::nullopt });
    }

    LuaV2::ActivationDecision WorldSession::activate(
        ActorId actor, const ActivationRequest& request, const LuaV2::ActivationService& rules,
        const std::function<void()>& beforeTravel, LuaV2::ActivationFailure* failure)
    {
        using Failure = LuaV2::ActivationFailure;
        if (failure)
            *failure = Failure::None;
        const auto reject = [&](Failure reason) {
            if (failure)
                *failure = reason;
            return LuaV2::ActivationDecision::Reject;
        };
        const auto player = mPlayers.find(actor);
        if (player == mPlayers.end())
            return reject(Failure::Unavailable);
        const auto sourceActor = mObjects->find("actor:" + std::to_string(actor));
        if (sourceActor && sourceActor->mState.mAttributes.contains("PlayerControlsDisabled")
            && sourceActor->mState.mAttributes.at("PlayerControlsDisabled") == LuaV2::Value(true))
            return reject(Failure::Controls);
        if (sourceActor && sourceActor->mState.mAttributes.contains("Dead")
            && sourceActor->mState.mAttributes.at("Dead") == LuaV2::Value(true))
            return reject(Failure::Controls);

        const auto target = mObjects->find(std::to_string(request.mTarget));
        const auto owner = mObjects->find("player:" + std::to_string(actor));
        if (!owner || !sourceActor || !target || target->mState.mStack)
            return reject(Failure::Unavailable);
        if (target->mState.mRevision != request.mExpectedRevision)
            return reject(Failure::Stale);
        if (!canInteract(sourceActor, target, request.mFocus, failure))
            return LuaV2::ActivationDecision::Reject;

        if (!mObjects->allowsActivation(owner, target, "Activate"))
            return reject(Failure::Interaction);

        const auto& state = target->mState;
        const auto actorId = sourceActor->mState.mId;
        const auto position = state.mPosition;
        // OnActivate consumes the request unless the attached script calls Activate.
        if (mObjects->mScriptActivation && mObjects->mScriptActivation(owner, target))
        {
            mObjects->activated(state, actorId, "Handled", position);
            return LuaV2::ActivationDecision::Handled;
        }

        std::string action;
        const auto decision = rules.decide({ actorId, player->second.mCharacter.toString(), state.mId,
            std::string(LuaV2::className(state.mKind)), "Player" }, &action);
        if (decision == LuaV2::ActivationDecision::Reject)
        {
            if (action == "Locked")
                return reject(Failure::Locked);
            if (action == "Progression")
                return reject(Failure::Progression);
            return reject(Failure::Rules);
        }
        if (decision == LuaV2::ActivationDecision::Handled)
            action = "Handled";
        else if (action == "Open" || action == "Close")
        {
            if (state.mKind == LuaV2::Kind::Activator)
                return startMechanism(state, action == "Open", actorId) ? decision : reject(Failure::InvalidAction);
            if (state.mKind != LuaV2::Kind::Door || state.mAttributes.contains("Teleport")
                || state.mRevision == std::numeric_limits<std::uint32_t>::max() || state.mOpen == (action == "Open"))
                return reject(Failure::InvalidAction);
            setDoorOpen(state, action == "Open", actorId);
            return decision;
        }
        else if (action == "Travel")
        {
            const auto portal = mPortals.find(request.mTarget);
            if (portal == mPortals.end() || !mObjects->mTravel)
                return reject(Failure::Travel);

            // Destination preparation can block the embedded server and its local client.
            if (beforeTravel)
                beforeTravel();
            if (!mObjects->mTravel(sourceActor, portal->second))
                return reject(Failure::Travel);
        }
        else if (action == "Interact" && mObjects->mInteract)
        {
            // A new conversation cannot replace an unanswered prompt.
            if (owner->mState.mInteraction)
                return reject(Failure::Busy);
            interact(owner, target, -1);
            if (!owner->mState.mInteraction)
                return reject(Failure::Interaction);
        }
        else
            return reject(Failure::InvalidAction);

        mObjects->activated(state, actorId, std::move(action), position);
        return decision;
    }

    std::optional<Physics::Scene::LocalBounds> WorldSession::itemBounds(const LuaV2::ObjectState& item)
    {
        if (!mWorldContent->mItemBounds)
            return {};
        const auto record = mObjects->record(item.mRecord);
        const auto& model = record ? record->mState.mModel : item.mModel;
        if (model.empty())
            return {};
        auto [it, inserted] = mItemBounds.try_emplace(model);
        if (inserted)
            it->second = mWorldContent->mItemBounds(model);
        return it->second;
    }

    bool WorldSession::inReach(const LuaV2::ObjectState& actor, const LuaV2::ObjectState& target,
        const LuaV2::InteractionFocus& focus)
    {
        if (!LuaV2::sharesSpace(actor.mParent, target.mParent))
            return false;

        const auto& feet = actor.mPosition;
        auto point = target.mPosition;
        const float distance = mObjects->interactionReach(actor, target);
        if (!mHasPhysics)
            return std::hypot(feet.mX - point.mX, feet.mY - point.mY, feet.mZ - point.mZ) <= distance;
        if (!loadRegion(actor.mParent))
            return false;

        const auto& scene = *mScenes.at(actor.mParent);
        const auto filter = mObjects->collisionFilter(mObjects->find(actor.mId));
        const float eyeHeight = mObjects->mCharacterSettings.mEyeHeight;
        const Physics::Point eyes{ feet.mX, feet.mY, feet.mZ + (eyeHeight > 0 ? eyeHeight : actor.mBounds.mHeight) };
        // Loose items use the same strict limit as placement. Other interactions allow
        // for the render eye offset on a server-confirmed surface.
        const float margin = target.mStack ? 0.f : 8.f;
        if (LuaV2::isA(target.mKind, "Actor"))
        {
            // Actors have upright bounds instead of a static collision mesh.
            point.mZ = std::clamp(eyes.mZ, point.mZ, point.mZ + target.mBounds.mHeight);
            const float dx = eyes.mX - point.mX;
            const float dy = eyes.mY - point.mY;
            const float length = std::hypot(dx, dy);
            if (length > 0)
            {
                const float scale = std::min(1.f, target.mBounds.mRadius / length);
                point.mX += dx * scale;
                point.mY += dy * scale;
            }
        }
        else if (target.mNetworkId != 0)
        {
            if (const auto reachable = scene.canReachBody(eyes, target.mNetworkId, distance, filter, focus.mHit, margin))
                return *reachable;
        }

        const auto reachable = [&](Physics::Point position) {
            return std::hypot(eyes.mX - position.mX, eyes.mY - position.mY, eyes.mZ - position.mZ) <= distance
                && scene.hasInteractionLineOfSight(eyes, position, target.mNetworkId, filter);
        };
        if (reachable(point))
            return true;
        if (!target.mStack)
            return false;

        // A loose item's pivot can be buried in its support. Use the rendered model's
        // centre as an independent sight target, still subject to the full reach check.
        if (const auto bounds = itemBounds(target))
        {
            const auto& angles = target.mRotation;
            const float rotation[] = { angles.mX, angles.mY, angles.mZ };
            const auto orientation = Misc::Convert::makeGlmQuat(rotation);
            const auto& center = bounds->mCenter;
            const auto offset = orientation * glm::vec3(center.mX, center.mY, center.mZ);
            point = { point.mX + offset.x, point.mY + offset.y, point.mZ + offset.z };
            if (reachable(point))
                return true;
            if (!focus.mHit)
                return false;

            // At maximum range or behind a shelf lip only the near face may be accessible.
            // Constrain the reported surface to the oriented bounds before trusting it.
            const auto& hit = *focus.mHit;
            const auto local = glm::inverse(orientation)
                * glm::vec3(hit.mX - point.mX, hit.mY - point.mY, hit.mZ - point.mZ);
            const auto& half = bounds->mHalfExtents;
            constexpr float tolerance = 0.1f;
            if (std::abs(local.x) > half.mX + tolerance || std::abs(local.y) > half.mY + tolerance
                || std::abs(local.z) > half.mZ + tolerance)
                return false;
        }
        else
        {
            // Retain a bounded fallback for items without render geometry.
            if (!focus.mHit)
                return false;
            const auto& hit = *focus.mHit;
            if (std::hypot(hit.mX - point.mX, hit.mY - point.mY, hit.mZ - point.mZ) > 16.f)
                return false;
        }
        return reachable(*focus.mHit)
            && scene.hasInteractionLineOfSight(*focus.mHit, point, target.mNetworkId, filter);
    }

    bool WorldSession::canInteract(const LuaV2::ObjectPtr& actor, const LuaV2::ObjectPtr& target,
        const LuaV2::InteractionFocus& focus, LuaV2::ActivationFailure* failure)
    {
        const auto deny = [&](LuaV2::ActivationFailure reason) {
            if (failure)
                *failure = reason;
            return false;
        };
        const bool ownInventory = actor && target && target->mState.mId == "inventory:" + actor->mState.mId;
        if (!mObjects->mReplication.interacts(actor, target)
            || (!ownInventory && !target->mState.mStack && target->mState.mKind != LuaV2::Kind::NPC
                && target->mState.mKind != LuaV2::Kind::Creature && target->mState.mKind != LuaV2::Kind::Activator
                && target->mState.mKind != LuaV2::Kind::Door))
            return deny(LuaV2::ActivationFailure::Permission);
        for (const auto& node : { actor, target })
        {
            for (const auto key : { "Dead", "Disabled", "KnockedDown" })
            {
                const auto& attributes = node->mPrivate.contains(key) ? node->mPrivate : node->mState.mAttributes;
                if (attributes.contains(key) && attributes.at(key) == LuaV2::Value(true))
                    return deny(LuaV2::ActivationFailure::Permission);
            }
        }
        if (mObjects->mCanInteract && !mObjects->mCanInteract(actor, target))
            return deny(LuaV2::ActivationFailure::Permission);
        if (ownInventory)
            return true;
        if (target->mState.mStack)
            return target->mState.mParent == "inventory:" + actor->mState.mId;
        return inReach(actor->mState, target->mState, focus) || deny(LuaV2::ActivationFailure::Reach);
    }

    void WorldSession::interact(const LuaV2::ObjectPtr& player, const LuaV2::ObjectPtr& target, LuaV2::InteractionInput choice)
    {
        auto state = player->mState;
        state.mInteraction.reset();
        const auto source = mObjects->find(state.mActor);
        if (choice.mIndex && mObjects->mInteract)
        {
            state.mInteraction = mObjects->mInteract(source, target, choice);
            if (state.mInteraction)
            {
                // A tool interaction may outlive its initiating stack. Only the server handler
                // can bind it to the user's own inventory, never to a client-supplied ID.
                auto& page = *state.mInteraction;
                auto anchor = target;
                if (target->mState.mStack && page.mTarget == "inventory:" + source->mState.mId)
                    anchor = mObjects->find(page.mTarget);
                if (!anchor || !anchor->mValid || !canInteract(source, anchor))
                    state.mInteraction.reset();
                else
                {
                    page.mTarget = anchor->mState.mId;
                    page.mRevision = ++mNextPage;
                }
            }
        }
        // Re-evaluate visibility on both grant and revocation, without giving container access.
        const auto refreshItems = [&](const auto& before, const auto& after) {
            if (before)
                for (const auto& [id, item] : before->mItems)
                    if (!after || !after->mItems.contains(id))
                        mObjects->refresh(id);
        };
        refreshItems(player->mState.mInteraction, state.mInteraction);
        refreshItems(state.mInteraction, player->mState.mInteraction);
        if (source && target && LuaV2::isA(target->mState.mKind, "Actor"))
        {
            const auto& attributes = target->mState.mAttributes;
            if (state.mInteraction)
                mObjects->setAttribute(target, "ConversationTarget", source->mState.mId, true);
            else if (attributes.contains("ConversationTarget")
                && attributes.at("ConversationTarget") == LuaV2::Value(source->mState.mId))
                mObjects->setAttribute(target, "ConversationTarget", std::nullopt, true);
        }
        mObjects->put(std::move(state));
    }

    void WorldSession::finishSpeech(ActorId id, std::uint32_t revision)
    {
        const auto player = mObjects->find("player:" + std::to_string(id));
        if (!player || !player->mState.mSpeech || player->mState.mSpeech->mRevision != revision)
            return;
        auto state = player->mState;
        state.mSpeech.reset();
        mObjects->put(std::move(state));
    }

    void WorldSession::updateInteraction(ActorId id, std::optional<LuaV2::InteractionChoice> choice)
    {
        const auto player = mObjects->find("player:" + std::to_string(id));
        if (!player)
            return;
        if (auto request = mObjects->mRequestedConversations.extract(player->mState.mActor))
        {
            const auto target = mObjects->find(request.mapped());
            if (!player->mState.mInteraction && target && canInteract(mObjects->find(player->mState.mActor), target))
            {
                interact(player, target, -1);
                return;
            }
        }
        if (!player->mState.mInteraction)
            return;
        const auto& page = *player->mState.mInteraction;
        const auto active = mPlayers.find(id);
        if (active != mPlayers.end() && active->second.mReading)
        {
            auto& reading = active->second.mReading;
            const auto target = mObjects->find(reading->mTarget);
            const auto actor = mObjects->find(player->mState.mActor);
            const bool fromWorld = reading->mAction == LuaV2::InventoryAction::Pickup;
            const bool valid = target && actor && page.mTarget == reading->mTarget
                && target->mState.mRevision == reading->mRevision && mObjects->mReplication.interacts(actor, target)
                && (fromWorld ? LuaV2::sharesSpace(actor->mState.mParent, target->mState.mParent)
                              : target->mState.mParent == "inventory:" + actor->mState.mId);
            const bool responded = choice && choice->mRevision == page.mRevision && choice->mIndex <= page.mOptions.size();
            if (valid && !responded)
                return;

            // Clear the reader first so OnPCAdd can open a new prompt immediately.
            auto request = std::move(*reading);
            reading.reset();
            auto state = player->mState;
            state.mInteraction.reset();
            mObjects->put(std::move(state));
            if (valid && fromWorld && choice && choice->mIndex == 1)
                mInventory->takeAfterReading(actor->mState.mId, request);
            return;
        }
        if (page.mTarget.starts_with("mwscript:"))
        {
            if (choice && mObjects->mScriptResponse && choice->mRevision == page.mRevision
                && choice->mIndex <= page.mOptions.size())
                mObjects->mScriptResponse(player, *choice);
            return;
        }
        const auto target = mObjects->find(page.mTarget);
        if (!canInteract(mObjects->find(player->mState.mActor), target))
            interact(player, target, 0);
        else if (choice && choice->mRevision == page.mRevision && choice->mIndex <= page.mOptions.size()
            && (choice->mIndex != 0 || page.canClose()))
            interact(player, target, { choice->mIndex, choice->mText, choice->mFields });
    }

    std::optional<ActorState> WorldSession::stepPlayer(
        ActorId id, std::optional<MovementIntent> input, const LuaV2::MovementService& rules, double seconds)
    {
        const auto player = mPlayers.find(id);
        if (player == mPlayers.end())
            return {};
        auto& active = player->second;
        auto& actor = active.mActor;
        if (input && input->mSequence <= actor.mMovementSequence)
            input.reset();
        // A rejected sample must still retire the corresponding predicted movement.
        const auto received = input ? input->mSequence : actor.mMovementSequence;
        const auto object = mObjects->find("actor:" + std::to_string(id));
        if (object && object->mState.mAttributes.contains("Dead") && object->mState.mAttributes.at("Dead") == LuaV2::Value(true))
            input.reset();
        if (object && input)
        {
            const auto disabled = [&](std::string_view key) {
                auto it = object->mState.mAttributes.find(key);
                return it != object->mState.mAttributes.end() && it->second == LuaV2::Value(true);
            };
            auto& movement = input->mInput;
            if (disabled("PlayerLookingDisabled"))
            {
                movement.mYaw = actor.mYaw;
                movement.mPitch = actor.mPitch;
            }
            if (disabled("PlayerControlsDisabled"))
            {
                const auto yaw = movement.mYaw;
                const auto pitch = movement.mPitch;
                movement = { .mYaw = yaw, .mPitch = pitch, .mHasFacing = true, .mThirdPerson = movement.mThirdPerson };
            }
            else if (disabled("PlayerJumpingDisabled"))
                input->mInput.mJump = false;
        }
        if (input && !rules.allows(active.mCharacter.toString(), input->mInput))
            input.reset();
        if (!input && !mHasPhysics && received == actor.mMovementSequence)
            return {};

        auto& remainder = active.mRemainder;
        const Physics::Point position{ static_cast<float>(actor.mX + remainder.mX),
            static_cast<float>(actor.mY + remainder.mY), static_cast<float>(actor.mZ + remainder.mZ) };
        const auto delta = [&] {
            Misc::Performance::Timer timer(&Misc::Performance::Cpu::mMovement);
            return rules.simulate(input ? input->mInput : LuaV2::Movement{}, seconds, position, actor.mInertia,
                "actor:" + std::to_string(id), actor.mRecovery);
        }();
        if (!delta)
            return {};

        if (object)
            object->mFlying = delta->mFlying;
        if (object && delta->mFatigue >= 0 && std::isfinite(delta->mFatigue))
            mObjects->setAttribute(object, "Fatigue", static_cast<double>(delta->mFatigue), false);

        // Publish the accepted pose, never a client-selected animation or a gameplay action.
        if (input && object)
        {
            const auto& movement = input->mInput;
            mObjects->setAttribute(object, "Running", movement.mRun && !movement.mSneak, true);
            mObjects->setAttribute(object, "Sneaking", movement.mSneak, true);
            const auto stance = movement.mStance == LuaV2::Stance::Weapon ? "Weapon"
                : movement.mStance == LuaV2::Stance::Spell ? "Spell" : "Nothing";
            mObjects->setAttribute(object, "Stance", std::string(stance), true);
            if (movement.mBlocking || object->mState.mAttributes.contains("Blocking"))
                mObjects->setAttribute(object, "Blocking", movement.mBlocking, true);
        }

        const auto previous = actor;
        actor.mInertia = delta->mInertia;
        actor.mRecovery = delta->mRecovery;
        actor.mGrounded = mHasPhysics && delta->mGrounded;
        if (object && mHasPhysics && mObjects->mSimulate && (delta->mLaunched || !previous.mGrounded || !actor.mGrounded))
            mObjects->mAirborneSteps.push_back({ object, actor.mTravelSequence, delta->mVerticalDelta,
                static_cast<float>(seconds), previous.mGrounded, actor.mGrounded, delta->mLaunched });
        actor.mMovementSequence = received;
        const auto advance = [](std::int32_t& position, double distance, double& fraction) {
            const double step = distance + fraction;
            const int whole = static_cast<int>(step);
            position = std::clamp(position + whole, -positionLimit, positionLimit);
            const bool atEdge = (position == positionLimit && step > 0) || (position == -positionLimit && step < 0);
            fraction = atEdge ? 0 : step - whole;
        };
        advance(actor.mX, delta->mX, remainder.mX);
        advance(actor.mY, delta->mY, remainder.mY);
        advance(actor.mZ, delta->mZ, remainder.mZ);
        if (input)
        {
            actor.mYaw = input->mInput.mYaw;
            actor.mPitch = input->mInput.mPitch;
        }
        auto& saved = mIdentity.mPositions.at(active.mCharacter);
        const bool thirdPerson = input ? input->mInput.mThirdPerson : saved.mThirdPerson;
        if (actor == previous && thirdPerson == saved.mThirdPerson)
            return {};
        if (actor.mX != previous.mX || actor.mY != previous.mY || actor.mZ != previous.mZ
            || actor.mYaw != previous.mYaw || actor.mPitch != previous.mPitch || thirdPerson != saved.mThirdPerson)
            mChangedPositions.insert(active.mCharacter);
        if (saved.mCell.starts_with("cell:Esm3ExteriorCell:"))
        {
            constexpr double size = ESM::Land::REAL_SIZE;
            const auto key = "cell:"
                + ESM::RefId::esm3ExteriorCell(
                    static_cast<int>(std::floor(actor.mX / size)), static_cast<int>(std::floor(actor.mY / size)))
                      .serializeText();
            // Predict from authoritative displacement. Only static query scenes can be
            // prepared ahead of scripts that decide which bodies should be simulated.
            if (rules.exteriorLookAhead() > 0 && mHasPhysics && !mObjects->mDynamics && mWorldContent->mIndex
                && mWorldContent->mLoadCollision && seconds > 0 && key == saved.mCell)
            {
                const double lead = rules.exteriorLookAhead() / seconds;
                predictRegions(actor, key, actor.mX + delta->mX * lead, actor.mY + delta->mY * lead, size);
            }
            if (key != saved.mCell)
            {
                if (loadRegion(key))
                {
                    if (const auto node = mObjects->find("actor:" + std::to_string(id)))
                        mObjects->mCrossings.push_back({ node, mObjects->find(saved.mCell), node->mState.mPosition });
                    saved.mCell = key;
                }
                else
                {
                    actor.mX = previous.mX;
                    actor.mY = previous.mY;
                    actor.mZ = previous.mZ;
                    actor.mInertia = {};
                    actor.mRecovery = {};
                    remainder = {};
                }
            }
        }
        saved.mX = actor.mX;
        saved.mY = actor.mY;
        saved.mZ = actor.mZ;
        saved.mYaw = actor.mYaw;
        saved.mPitch = actor.mPitch;
        saved.mThirdPerson = thirdPerson;
        if (const auto node = mObjects->find("actor:" + std::to_string(id)))
            updateActor(actor, node->mState.mName);
        return actor;
    }
}
