#include "mapservice.hpp"

#include "../../datatypes/imageresource.hpp"
#include "../../../mwbase/environment.hpp"
#include "../../../mwbase/world.hpp"
#include "../../../mwrender/maprenderer.hpp"
#include "../../../mwgui/windowmanagerimp.hpp"
#include "../../../mwrender/atlas.hpp"
#include "../../../mwrender/globalmap.hpp"
#include "../../../mwrender/localmap.hpp"
#include "../../../mwworld/cellstore.hpp"
#include "../../../mwworld/player.hpp"

#include <components/lua/binding.hpp>
#include <components/lua/sharedvalues.hpp>
#include <components/misc/constants.hpp>
#include <components/settings/values.hpp>

#include <cmath>
#include <osg/Texture2D>

namespace LuaV2
{
    using namespace LuaUtil::Binding;
    namespace
    {
        int state(lua_State* lua);
        int localTile(lua_State* lua);
        int worldImage(lua_State* lua);
        int configure(lua_State* lua);
        int projectLocal(lua_State* lua);
        int revealArea(lua_State* lua);
        int opacity(lua_State* lua);
        int explore(lua_State* lua);
        int visit(lua_State* lua);
        int setLocalMarkers(lua_State* lua);
        int locations(lua_State* lua);
        int notes(lua_State* lua);
        int setNote(lua_State* lua);
    }

    void registerMapService(lua_State* lua)
    {
        lua_newtable(lua);
        setFunction<state>(lua, "GetState");
        setFunction<localTile>(lua, "GetTile");
        setFunction<worldImage>(lua, "GetWorldImage");
        setFunction<configure>(lua, "Configure");
        setFunction<projectLocal>(lua, "ProjectLocal");
        setFunction<revealArea>(lua, "RevealArea");
        setFunction<opacity>(lua, "GetFogOpacity");
        setFunction<explore>(lua, "ExploreTile");
        setFunction<visit>(lua, "AddLocation");
        setFunction<setLocalMarkers>(lua, "SetLocalMarkers");
        setFunction<locations>(lua, "GetLocations");
        setFunction<notes>(lua, "GetNotes");
        setFunction<setNote>(lua, "SetNote");
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "MapService");
    }

    namespace
    {
        MWRender::MapRenderer& map()
        {
            return static_cast<MWGui::WindowManager&>(*MWBase::Environment::get().getWindowManager()).mapRenderer();
        }

        void number(lua_State* lua, const char* key, double value)
        {
            lua_pushnumber(lua, value);
            lua_setfield(lua, -2, key);
        }

        int configure(lua_State* lua)
        {
            const auto palette = checkString(lua, 2);
            const int pixels = lua_isnoneornil(lua, 3) ? Settings::map().mGlobalMapCellSize.get() : checkInteger<int>(lua, 3);
            if (pixels < 1 || pixels > 50)
                throw std::invalid_argument("Map resolution must be between 1 and 50 pixels per tile");
            map().configure(palette, pixels);
            return 0;
        }

        MyGUI::IntRect grid(MWRender::MapRenderer& view)
        {
            const auto& cell = *view.activeCell();
            if (!cell.isExterior())
                return view.localMap().getInteriorGrid();
            const int x = cell.getGridX(), y = cell.getGridY();
            const int radius = Constants::CellGridRadius;
            return { x - radius, y - radius, x + radius, y + radius };
        }

        int state(lua_State* lua)
        {
            auto& view = map();
            const auto* cell = view.activeCell();
            if (!cell)
                return 0;

            const auto bounds = grid(view);
            auto& world = *MWBase::Environment::get().getWorld();
            const auto pos = cell->isExterior() ? world.getPlayerPtr().getRefData().getPosition().asVec3()
                                                : world.getPlayer().getLastKnownExteriorPosition();
            float x = 0, y = 0;
            if (auto* global = view.worldMap())
                global->worldPosToImageSpace(pos.x(), pos.y(), x, y);
            const auto direction = view.direction();
            lua_newtable(lua);
            pushString(lua, world.getCellName(*cell));
            lua_setfield(lua, -2, "Name");
            number(lua, "Revision", view.mapRevision());
            number(lua, "Left", bounds.left);
            number(lua, "Right", bounds.right);
            number(lua, "Top", bounds.top);
            number(lua, "Bottom", bounds.bottom);
            number(lua, "TileSize", Settings::map().mLocalMapWidgetSize.get());
            number(lua, "X", view.playerPosition().x());
            number(lua, "Y", view.playerPosition().y());
            number(lua, "TileWorldSize", view.localMap().tileWorldSize());
            if (const auto* global = view.worldMap())
                number(lua, "WorldTileSize", global->getPixelsPerCell());
            lua_pushboolean(lua, cell->isExterior());
            lua_setfield(lua, -2, "Exterior");
            pushString(lua, cell->getNameId());
            lua_setfield(lua, -2, "CellName");
            if (cell->isExterior())
            {
                number(lua, "GridX", cell->getGridX());
                number(lua, "GridY", cell->getGridY());
            }
            number(lua, "WorldX", x);
            number(lua, "WorldY", y);
            number(lua, "Heading", std::atan2(direction.x(), direction.y()));
            lua_pushboolean(lua, view.fogEnabled());
            lua_setfield(lua, -2, "Fog");
            return 1;
        }

        void image(lua_State* lua, std::unique_ptr<MyGUI::ITexture> texture, bool flip)
        {
            if (!texture)
            {
                lua_pushnil(lua);
                return;
            }
            const MyGUI::IntSize size(texture->getWidth(), texture->getHeight());
            pushUserdata(lua, imageResourceType, ImageResource{ std::move(texture), size, flip });
        }

        int localTile(lua_State* lua)
        {
            auto& view = map();
            const int x = checkInteger<int>(lua, 2);
            const int y = checkInteger<int>(lua, 3);
            if (!view.activeCell() || !grid(view).inside({ x, y }))
                return 0;
            // A full-size view may need adjacent tiles that the small HUD has never displayed.
            if (view.activeCell()->isExterior() && !view.localMap().getMapTexture(x, y))
            {
                for (const auto* active : MWBase::Environment::get().getWorld()->getActiveCells())
                {
                    if (active->isExterior() && active->getCell()->getGridX() == x && active->getCell()->getGridY() == y)
                    {
                        view.localMap().requestMap(active);
                        break;
                    }
                }
            }
            image(lua, view.localMap().makeMapGuiTexture(x, y), true);
            image(lua, view.localMap().makeFogOfWarGuiTexture(x, y), false);
            return 2;
        }

        int worldImage(lua_State* lua)
        {
            if (!map().worldMap())
                return 0;
            auto& renderer = *map().worldMap();
            renderer.ensureLoaded();
            image(lua, renderer.makeBaseGuiTexture(), true);
            image(lua, renderer.makeOverlayGuiTexture(), true);
            LuaUtil::pushMathValue(lua, Misc::Color::fromVec(renderer.getBackgroundColor()));
            return 3;
        }

        float coordinate(lua_State* lua, int index)
        {
            const auto value = checkNumber(lua, index);
            if (!std::isfinite(value) || std::abs(value) > 1e8)
                throw std::invalid_argument("Invalid map coordinate");
            return static_cast<float>(value);
        }

        int projectLocal(lua_State* lua)
        {
            auto& view = map();
            if (!view.activeCell())
                return 0;
            float x = coordinate(lua, 2), y = coordinate(lua, 3);
            if (view.activeCell()->isExterior())
            {
                x /= view.localMap().tileWorldSize();
                y /= view.localMap().tileWorldSize();
            }
            else
            {
                float u, v;
                int i, j;
                view.localMap().worldToInteriorMapPosition({ x, y }, u, v, i, j);
                x = i + u;
                y = j + 1.f - v;
            }
            lua_pushnumber(lua, x);
            lua_pushnumber(lua, y);
            return 2;
        }

        int revealArea(lua_State* lua)
        {
            const float radius = coordinate(lua, 4);
            if (radius < 0.00001f || radius > 32)
                throw std::invalid_argument("Reveal radius must be positive and at most 32 tiles");
            map().localMap().revealArea(coordinate(lua, 2), coordinate(lua, 3), radius);
            return 0;
        }

        int opacity(lua_State* lua)
        {
            lua_pushnumber(lua, map().localMap().fogOpacity(coordinate(lua, 2), coordinate(lua, 3)));
            return 1;
        }

        int explore(lua_State* lua)
        {
            auto& view = map();
            const int x = checkInteger<int>(lua, 2), y = checkInteger<int>(lua, 3);
            const bool ready = view.activeCell() && view.activeCell()->isExterior() && view.worldMap()
                && grid(view).inside({ x, y }) && view.localMap().getMapTexture(x, y);
            if (ready)
                view.explore(x, y);
            lua_pushboolean(lua, ready);
            return 1;
        }

        int visit(lua_State* lua)
        {
            const auto name = checkString(lua, 2);
            if (name.empty() || name.size() > 1024)
                throw std::invalid_argument("Invalid map location name");
            map().visit(checkInteger<int>(lua, 3), checkInteger<int>(lua, 4), std::string(name));
            return 0;
        }

        void addPoint(lua_State* lua, int& index, std::string_view name, double x, double y)
        {
            lua_newtable(lua);
            pushString(lua, name);
            lua_setfield(lua, -2, "Name");
            number(lua, "X", x);
            number(lua, "Y", y);
            lua_rawseti(lua, -2, ++index);
        }

        int setLocalMarkers(lua_State* lua)
        {
            luaL_checktype(lua, 2, LUA_TTABLE);
            const int count = lua_objlen(lua, 2);
            std::vector<MWRender::LocalMap::Marker> markers;
            for (int i = 1; i <= count; ++i)
            {
                lua_rawgeti(lua, 2, i);
                luaL_checktype(lua, -1, LUA_TTABLE);
                lua_rawgetfield(lua, -1, "Name");
                lua_rawgetfield(lua, -2, "X");
                lua_rawgetfield(lua, -3, "Y");
                markers.push_back({ std::string(checkString(lua, -3)), coordinate(lua, -2), coordinate(lua, -1) });
                lua_pop(lua, 4);
            }
            map().localMap().setMarkers(std::move(markers));
            return 0;
        }

        int locations(lua_State* lua)
        {
            auto& view = map();
            int index = 0;
            lua_newtable(lua);
            if (!view.atlas() || !view.worldMap())
                return 1;
            const int size = view.localMap().tileWorldSize();
            for (const auto& [coords, name] : view.atlas()->locations())
            {
                float x, y;
                view.worldMap()->worldPosToImageSpace((coords.first + .5f) * size, (coords.second + .5f) * size, x, y);
                addPoint(lua, index, name, x, y);
            }
            return 1;
        }

        std::string noteLayer(const MWWorld::Cell& cell)
        {
            return cell.isExterior() ? "exterior" : "interior:" + std::string(cell.getNameId());
        }

        int notes(lua_State* lua)
        {
            auto& view = map();
            int index = 0;
            lua_newtable(lua);
            if (view.activeCell() && view.atlas())
                for (const auto& note : view.atlas()->notes(noteLayer(*view.activeCell())))
                    addPoint(lua, index, note.mText, note.mX, note.mY);
            return 1;
        }

        int setNote(lua_State* lua)
        {
            auto& view = map();
            const auto x = checkNumber(lua, 2);
            const auto y = checkNumber(lua, 3);
            const auto text = checkString(lua, 4);
            if (!std::isfinite(x) || !std::isfinite(y) || text.size() > 1024)
                throw std::invalid_argument("Invalid map annotation");
            if (!view.activeCell() || !view.atlas())
                return 0;
            view.atlas()->setNote(noteLayer(*view.activeCell()), static_cast<float>(x), static_cast<float>(y), text);
            return 0;
        }
    }
}
