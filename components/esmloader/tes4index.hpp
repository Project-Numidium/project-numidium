#ifndef NUMIDIUM_COMPONENTS_ESMLOADER_TES4INDEX_HPP
#define NUMIDIUM_COMPONENTS_ESMLOADER_TES4INDEX_HPP

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <components/esm4/lighting.hpp>
#include <components/navigation/pathnetwork.hpp>
#include <components/esm4/loadrefr.hpp>
#include <components/luav2/recordcatalog.hpp>
#include <components/luav2/sessionrules.hpp>
#include <components/luav2/world.hpp>

namespace EsmLoader
{
    struct CellContent;
    struct WorldContent;

    // Keep the winning record's file separate from the plugin that owns its FormID.
    struct Tes4Location
    {
        ESM::FormId mCell;
        std::size_t mFile;
        std::size_t mOffset;
        std::uint32_t mType;
        bool mDeleted;
    };

    struct Tes4Interior
    {
        std::string mEditorId;
        std::string mName;
        ESM4::Lighting mLighting;
        std::optional<float> mWater;
        std::vector<ESM::FormId> mChildren;
    };

    enum class Tes4Disposition
    {
        Placed,
        Marker,
        Disabled,
        Deleted,
        Actor,
        NoModel,
        Lod,
        Unsupported,
        MissingBase,
    };

    struct Tes4Placement
    {
        std::string mKey;
        std::string mBaseKey;
        std::uint32_t mType;
        std::string mBaseType;
        ESM4::Reference mReference;
        Tes4Disposition mDisposition;
    };

    struct Tes4Cell
    {
        std::string mKey;
        std::string mDisplayName;
        ESM4::Lighting mLighting;
        std::vector<Tes4Placement> mReferences;
        std::map<std::uint32_t, std::size_t> mOtherChildren;
    };

    struct Tes4Index
    {
        std::vector<std::filesystem::path> mFiles;
        std::vector<std::string> mNames;
        std::map<std::string, int> mIndices;
        std::shared_ptr<const LuaV2::RecordCatalog> mRecords;
        std::map<std::string, LuaV2::Mechanism> mMechanisms;
        std::map<ESM::FormId, Tes4Interior> mInteriors;
        std::map<std::string, ESM::FormId> mCells;
        std::map<ESM::FormId, ESM::FormId> mExteriorWorlds;
        std::optional<LuaV2::ReferenceSnapshot> readPlacement(ESM::FormId id) const;
        std::unordered_map<ESM::FormId, Tes4Location> mLocations;
        std::unordered_map<ESM::FormId, std::uint32_t> mUnsupportedBases;

        std::string key(ESM::FormId id) const;
        const Tes4Interior* findCell(std::string_view name) const;
        CellContent readCell(std::string_view name) const;
    };

    // Returns null for TES3 content. The index can be reused by the catalog and streamed cells.
    std::shared_ptr<const Tes4Index> loadTes4Index(std::span<const std::filesystem::path> files,
        const std::function<void(std::size_t, float)>& progress = {}, bool interiors = true);
    WorldContent loadTes4World(std::shared_ptr<const Tes4Index> index, std::string_view cell,
        std::span<const std::string> additional, std::string_view fallback);
}

#endif
