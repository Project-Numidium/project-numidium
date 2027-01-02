#ifndef NUMIDIUM_COMPONENTS_ESMLOADER_WORLDCONTENT_H
#define NUMIDIUM_COMPONENTS_ESMLOADER_WORLDCONTENT_H

#include <filesystem>
#include <functional>
#include <map>
#include <span>
#include <string_view>

#include <components/esm/formid.hpp>
#include <components/esm/position.hpp>
#include <components/esm3/landrecorddata.hpp>
#include <components/esm3/loaddial.hpp>
#include <components/esm3/loadgmst.hpp>
#include <components/navigation/pathnetwork.hpp>
#include <components/luav2/inventory.hpp>
#include <components/luav2/sessionrules.hpp>
#include <components/mwscript/catalog.hpp>
#include <components/physics/scene.hpp>
#include <components/vfs/pathutil.hpp>

namespace EsmLoader
{
    struct Placement
    {
        std::uint32_t mId;
        VFS::Path::Normalized mModel;
        ESM::Position mPosition;
        float mScale;
        bool mNoSettle = false;
    };

    struct CellIndex;
    struct Tes4Cell;

    // Scenery has no simulation state until a script requests a specific placement.
    struct Scenery
    {
        std::uint32_t mId;
        ESM::RefId mBase;
        ESM::Position mPosition;
    };

    struct Marker
    {
        LuaV2::Destination mPlacement;
        std::string mLinkedCell;
    };

    struct PlacementSequence
    {
        float mSeconds = 0;
        Physics::PartTrack mTrack;
        std::multimap<float, std::string> mEvents;
    };

    using PlacementSequences = std::map<std::string, PlacementSequence, std::less<>>;

    struct CellContent
    {
        std::shared_ptr<const Tes4Cell> mTes4;
        ESM::FormId mDoor{};
        ESM::Position mDoorPosition{};
        std::optional<ESM::Position> mEntry;
        std::optional<ESM::Position> markerTransform(std::string_view marker) const;
        std::vector<Placement> mPlacements;
        std::vector<Scenery> mScenery;
        std::map<std::uint32_t, LuaV2::EnableLink> mEnableLinks;
        std::optional<LuaV2::ObjectState> scenery(std::uint32_t id, const LuaV2::RecordCatalog& records) const;
        std::map<std::uint32_t, LuaV2::Mechanism> mMechanisms;
        std::map<std::uint32_t, PlacementSequences> mSequences;

        const PlacementSequence* sequence(const LuaV2::ObjectState& state) const
        {
            const auto it = state.mAttributes.find("AnimationSequence");
            if (it == state.mAttributes.end())
                return nullptr;
            const auto* name = std::get_if<std::string>(&it->second);
            const auto clips = mSequences.find(state.mNetworkId);
            if (!name || clips == mSequences.end())
                return nullptr;
            const auto clip = clips->second.find(*name);
            return clip == clips->second.end() ? nullptr : &clip->second;
        }
        std::map<std::uint32_t, LuaV2::ObjectState> mActivators;
        std::shared_ptr<const Physics::Scene> mTriggers;
        Physics::Geometry mGeometry;
        std::map<std::uint32_t, Physics::Transform> mOpenDoors;
        std::optional<float> mWaterLevel;
        std::string mCellName;
        std::shared_ptr<ESM::LandRecordData> mLand;
        std::shared_ptr<const Navigation::PathNetwork> mPathgrid;
        ESM::RefId mRegion;
        LuaV2::Attributes mEnvironment;
        std::map<std::string, LuaV2::ObjectState> mDoorRecords;
        std::vector<LuaV2::ObjectState> mObjects;
        std::map<std::uint32_t, LuaV2::Destination> mPortals;
        std::map<std::uint32_t, LuaV2::ObjectState> mDoors;
    };

    // Shared plugin records and the initial cell. Other interiors and exteriors stream from the index.
    struct WorldContent : CellContent
    {
        std::shared_ptr<const LuaV2::RecordCatalog> mRecords;
        std::string mPlayerRecord = "record:player";
        bool mRequireExactContent = false;
        bool mCheckpointOnShutdown = false;
        std::vector<std::string> mTransientAttributes;
        std::map<ESM::RefId, CellContent> mAdditionalCells;
        std::shared_ptr<const CellIndex> mIndex;
        std::function<LuaV2::World::AnimationKeys(std::string_view)> mLoadAnimationKeys;
        std::function<void(CellContent&)> mLoadCollision;
        std::function<Physics::ActorBounds(const LuaV2::ObjectState&, const LuaV2::RecordCatalog*)> mActorBounds;
        std::function<Physics::Point(std::string_view)> mCollisionHalfExtents;
        Physics::InteractionMeshLoader mLoadInteractionMesh;
        std::function<std::shared_ptr<const Resource::CollisionShape>(std::string_view)> mLoadRagdoll;
        std::function<std::optional<Physics::Scene::LocalBounds>(std::string_view)> mItemBounds;
        std::optional<LuaV2::ReferenceSnapshot> readPlacement(std::uint32_t id) const;
        std::vector<std::uint32_t> placementsForRecord(std::string_view record) const;
        std::optional<std::string> resolveCell(std::string_view name) const;
        std::optional<LuaV2::Destination> markerPlacement(std::string_view cell, std::string_view marker) const;
        std::optional<Marker> closestMarker(
            std::string_view cell, LuaV2::Point origin, std::string_view marker) const;
        CellContent readCell(std::string_view name) const;
        std::map<std::string, double> mPlayerAttributes;
        LuaV2::InventoryCatalog mInventory;
        std::map<ESM::RefId, ESM::Dialogue> mDialogues;
        MWScriptServer::Catalog mScripts;
        std::map<ESM::RefId, ESM::GameSetting> mSettings;
    };

    WorldContent loadWorldContent(std::span<const std::filesystem::path> content, std::string_view cellName,
        std::span<const std::string> additional = {}, bool normaliseRaceSpeed = false,
        const std::function<void(std::size_t, float)>& progress = {}, std::string_view fallbackCell = {},
        const std::function<void(std::size_t, float)>& recordProgress = {});
}

#endif
