#include "landbindings.hpp"
#include "nativefunction.hpp"
#include <components/misc/vector.hpp>

#include <span>
#include <string>

#include <components/esm/refid.hpp>
#include <components/esm/util.hpp>
#include <components/esmterrain/storage.hpp>
#include <components/lua/luastate.hpp>
#include <components/misc/convert.hpp>
#include <components/vfs/pathutil.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/world.hpp"
#include "../mwworld/cellstore.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/worldmodel.hpp"

#include "context.hpp"
#include "object.hpp"

namespace
{
    // Takes in a corrected world pos to match the visuals.
    ESMTerrain::UniqueTextureId getTextureAt(const std::span<const std::uint16_t> landData, const int plugin,
        const Misc::Vec3f& correctedWorldPos, const float cellSize)
    {
        int cellX = static_cast<int>(std::floor(correctedWorldPos.x() / cellSize));
        int cellY = static_cast<int>(std::floor(correctedWorldPos.y() / cellSize));

        // Normalized position in the cell
        float nX = (correctedWorldPos.x() - (cellX * cellSize)) / cellSize;
        float nY = (correctedWorldPos.y() - (cellY * cellSize)) / cellSize;

        int startX = static_cast<int>(nX * ESM::Land::LAND_TEXTURE_SIZE);
        int startY = static_cast<int>(nY * ESM::Land::LAND_TEXTURE_SIZE);

        assert(startX < ESM::Land::LAND_TEXTURE_SIZE);
        assert(startY < ESM::Land::LAND_TEXTURE_SIZE);

        const std::uint16_t tex = landData[startY * ESM::Land::LAND_TEXTURE_SIZE + startX];
        if (tex == 0)
            return { 0, 0 }; // vtex 0 is always the base texture, regardless of plugin

        return { tex, plugin };
    }

    const ESM::RefId worldspaceAt(lua_State* lua, int index)
    {
        const MWWorld::Cell* cell = nullptr;
        if (const auto* global = MWLua::readGlobalCell(lua, index))
            cell = global->mStore->getCell();
        else if (const auto* local = MWLua::readLocalCell(lua, index))
            cell = local->mStore->getCell();
        else if (lua_type(lua, index) == LUA_TSTRING)
        {
            const auto id = LuaUtil::Binding::checkString(lua, index);
            if (!id.empty())
                cell = MWBase::Environment::get().getWorldModel()->getCell(ESM::RefId::deserializeText(id)).getCell();
        }
        if (cell == nullptr)
            throw std::runtime_error("Invalid cell");
        else if (!cell->isExterior())
            throw std::runtime_error("Cell cannot be interior");

        return cell->getWorldSpace();
    }
}

namespace MWLua
{
    void pushCoreLandBindings(lua_State* lua)
    {
        using namespace LuaUtil::Binding;
        lua_newtable(lua);

        setFunction<+[](lua_State* state) -> int {
            const auto pos = Native::read<glm::vec3>(state, 1);
            const auto worldspace = worldspaceAt(state, 2);
            lua_pushnumber(state,
                MWBase::Environment::get().getWorld()->getTerrainHeightAt(Misc::Convert::fromGlm(pos), worldspace));
            return 1;
        }>(lua, "getHeightAt");

        setFunction<+[](lua_State* state) -> int {
            const auto pos = Misc::Convert::fromGlm(Native::read<glm::vec3>(state, 1));
            const MWWorld::ESMStore& store = *MWBase::Environment::get().getESMStore();
            const MWWorld::Store<ESM::Land>& landStore = store.get<ESM::Land>();
            ESM::RefId worldspace = worldspaceAt(state, 2);

            if (worldspace != ESM::Cell::sDefaultWorldspaceId)
                return 0;

            const int cellSize = ESM::getCellSize(worldspace);
            const float offset = (cellSize / ESM::LandRecordData::sLandTextureSize) * 0.25f;
            const Misc::Vec3f correctedPos = pos + Misc::Vec3f{ -offset, +offset, 0.0f };

            const ESM::Land* land = nullptr;
            const ESM::Land::LandData* landData = nullptr;

            int cellX = static_cast<int>(std::floor(correctedPos.x() / cellSize));
            int cellY = static_cast<int>(std::floor(correctedPos.y() / cellSize));

            land = landStore.search(cellX, cellY);

            if (land != nullptr)
                landData = land->getLandData(ESM::Land::DATA_VTEX);

            // If we fail to preload land data, return, we need to be able to get *any* land to know how to correct
            // the position used to sample terrain
            if (landData == nullptr)
                return 0;

            const ESMTerrain::UniqueTextureId textureId
                = getTextureAt(landData->mTextures, land->getPlugin(), correctedPos, static_cast<float>(cellSize));

            // Need to check for 0, 0 so that we can safely subtract 1 later, as per documentation on UniqueTextureId
            if (textureId.first == 0)
                return 0;

            const ESM::Path* const texturePath
                = store.get<ESM::LandTexture>().search(textureId.first - 1, textureId.second);
            if (texturePath == nullptr)
                return 0;

            pushString(state, texturePath->getOriginal());
            const auto& contentList = MWBase::Environment::get().getWorld()->getContentFiles();
            if (textureId.second >= 0 && static_cast<size_t>(textureId.second) < contentList.size())
            {
                pushString(state, contentList[textureId.second]);
                return 2;
            }
            return 1;
        }>(lua, "getTextureAt");
        LuaUtil::wrapReadOnly(lua);
    }
}
