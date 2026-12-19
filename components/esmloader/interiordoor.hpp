#ifndef NUMIDIUM_COMPONENTS_ESMLOADER_INTERIORDOOR_H
#define NUMIDIUM_COMPONENTS_ESMLOADER_INTERIORDOOR_H

#include <filesystem>
#include <functional>
#include <map>
#include <span>
#include <string_view>

#include <components/esm/formid.hpp>
#include <components/esm/position.hpp>
#include <components/esm3/loaddial.hpp>
#include <components/esm3/loadpgrd.hpp>
#include <components/esm3/landrecorddata.hpp>
#include <components/esm3/loadgmst.hpp>
#include <components/luav2/inventory.hpp>
#include <components/physics/scene.hpp>
#include <components/mwscript/catalog.hpp>
#include <components/vfs/pathutil.hpp>

namespace MWScriptServer { class Runtime; }

namespace EsmLoader
{
    struct Placement
    {
        std::uint32_t mId;
        VFS::Path::Normalized mModel;
        ESM::Position mPosition;
        float mScale;
    };

    struct CellIndex;

    struct InteriorCell
    {
        ESM::FormId mDoor{};
        ESM::Position mDoorPosition{};
        std::optional<ESM::Position> mEntry;
        std::vector<Placement> mPlacements;
        Physics::Geometry mGeometry;
        std::vector<Placement> mActorModels;
        std::map<std::uint32_t, Physics::CharacterSettings> mActorShapes;
        std::map<std::uint32_t, Physics::Transform> mOpenDoors;
        std::optional<float> mWaterLevel;
        std::string mCellName;
        std::shared_ptr<ESM::LandRecordData> mLand;
        std::shared_ptr<const ESM::Pathgrid> mPathgrid;
        ESM::RefId mRegion;
        LuaV2::Attributes mEnvironment;
        std::map<std::string, LuaV2::ObjectState> mDoorRecords;
        std::vector<LuaV2::ObjectState> mObjects;
        std::map<std::uint32_t, LuaV2::Destination> mPortals;
        std::map<std::uint32_t, LuaV2::ObjectState> mDoors;
    };

    // One plugin catalog, with independent placements and geometry for each active interior.
    struct Interior : InteriorCell
    {
        std::map<ESM::RefId, InteriorCell> mAdditionalCells;
        std::shared_ptr<const CellIndex> mIndex;
        std::function<LuaV2::World::AnimationKeys(std::string_view)> mLoadAnimationKeys;
        std::function<void(InteriorCell&)> mLoadCollision;
        Physics::InteractionMeshLoader mLoadInteractionMesh;
        std::function<Physics::Point(std::string_view)> mItemBase;
        std::optional<std::string> resolveCell(std::string_view name) const;
        std::optional<LuaV2::Destination> closestMarker(
            std::string_view cell, LuaV2::Point origin, std::string_view marker) const;
        InteriorCell readCell(std::string_view name) const;
        std::map<std::string, double> mPlayerAttributes;
        LuaV2::InventoryCatalog mInventory;
        std::map<ESM::RefId, ESM::Dialogue> mDialogues;
        LuaV2::World::VoiceLine voice(const LuaV2::ObjectPtr& speaker, MWScriptServer::Runtime& runtime,
            const LuaV2::ObjectPtr& player, std::string_view topic, int roll) const;
        LuaV2::World::Responses responses(const LuaV2::ObjectState& target,
            MWScriptServer::Runtime* runtime = nullptr, LuaV2::ObjectPtr player = {},
            std::optional<std::string_view> selected = {}) const;
        MWScriptServer::Catalog mScripts;
        std::map<ESM::RefId, ESM::GameSetting> mSettings;
    };

    Interior loadInterior(std::span<const std::filesystem::path> content, std::string_view cellName,
        std::span<const std::string> additional = {}, bool normaliseRaceSpeed = false,
        const std::function<void(std::size_t, float)>& progress = {});
}

#endif
