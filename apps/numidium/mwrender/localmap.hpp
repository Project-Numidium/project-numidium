#ifndef GAME_RENDER_LOCALMAP_H
#define GAME_RENDER_LOCALMAP_H

#include <components/misc/bounds.hpp>
#include <components/misc/rotation.hpp>
#include <components/render/uitexture.hpp>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include <components/render/image.hpp>

#include <MyGUI_Types.h>
#include <glm/mat4x4.hpp>

namespace MyGUIPlatform
{
    struct RgbaStream;
}

namespace MyGUI
{
    class ITexture;
}

namespace MWWorld
{
    class CellStore;
}

namespace ESM
{
    struct FogTexture;
}


namespace MWRender
{
    // The map tile outlives the one-shot camera that described it.
    struct MapView final : Render::UiTexture
    {
        glm::mat4 mProjection, mView;
        explicit MapView(unsigned size)
            : UiTexture(size, size)
        {
        }
    };

    class MapCapture
    {
    public:
        using Receive = std::function<void(const Render::Image&)>;
        virtual ~MapCapture() = default;
        virtual void captureTile(Render::UiTexturePtr texture, Receive receive) = 0;
    };

    class Atlas;

    ///
    /// \brief Local map rendering
    ///
    class LocalMap
    {
    public:
        using BoundsProvider = std::function<Misc::Boundsf(const MWWorld::CellStore*)>;
        LocalMap(BoundsProvider bounds, MapCapture& capture);
        MapCapture& capture() const { return mCapture; }
        ~LocalMap();

        /**
         * Clear all savegame-specific data (i.e. fog of war textures)
         */
        void clear();

        /**
         * Request a map render for the given cell. Render textures will be immediately created and can be retrieved
         * with the getMapTexture function.
         */
        void requestMap(const MWWorld::CellStore* cell);

        void addCell(MWWorld::CellStore* cell);
        void removeExteriorCell(int x, int y);

        void removeCell(MWWorld::CellStore* cell);

        Render::UiTexturePtr getMapTexture(int x, int y);

        /// Return nullptr if the segment has no map texture yet.
        std::unique_ptr<MyGUI::ITexture> makeMapGuiTexture(int x, int y);

        /// Return nullptr if the segment has no fog of war texture.
        std::unique_ptr<MyGUI::ITexture> makeFogOfWarGuiTexture(int x, int y);

        /**
         * Set the position & direction of the player, and returns the position in map space through the reference
         * parameters.
         * @remarks This is used to draw a "fog of war" effect
         * to hide areas on the map the player has not discovered yet.
         */
        void revealArea(float mapX, float mapY, float radius);
        float fogOpacity(float mapX, float mapY) const;
        int tileWorldSize() const { return mMapWorldSize; }

        void updatePlayer(const Misc::Vec3f& position, const Misc::Rotation& orientation, float& u, float& v, int& x,
            int& y, Misc::Vec3f& direction);

        /**
         * Save the fog of war for this cell to its CellStore.
         * @remarks This should be called when unloading a cell, and for all active cells prior to saving the game.
         */
        void saveFogOfWar(MWWorld::CellStore* cell) const;

        /**
         * Get the interior map texture index and normalized position on this texture, given a world position
         */
        void worldToInteriorMapPosition(Misc::Vec2f pos, float& nX, float& nY, int& x, int& y) const;

        Misc::Vec2f interiorMapToWorldPosition(float nX, float nY, int x, int y) const;

        MyGUI::IntRect getInteriorGrid() const;
        void setAtlas(Atlas* atlas, std::string_view interior);

    private:
        MapCapture& mCapture;
        BoundsProvider mCellBounds;

        enum NeighbourCellFlag : std::uint8_t
        {
            NeighbourCellTopLeft = 1,
            NeighbourCellTopCenter = 1 << 1,
            NeighbourCellTopRight = 1 << 2,
            NeighbourCellMiddleLeft = 1 << 3,
            NeighbourCellMiddleRight = 1 << 4,
            NeighbourCellBottomLeft = 1 << 5,
            NeighbourCellBottomCenter = 1 << 6,
            NeighbourCellBottomRight = 1 << 7,
        };

        struct MapSegment
        {
            void initFogOfWar();
            void loadFogOfWar(const ESM::FogTexture& fog);
            void saveFogOfWar(ESM::FogTexture& fog) const;
            void createFogOfWarTexture();

            std::uint8_t mLastRenderNeighbourFlags = 0;
            std::string mTileKey;
            bool mHasFogState = false;
            Render::UiTexturePtr mMapTexture;
            std::shared_ptr<MyGUIPlatform::RgbaStream> mFogOfWarTexture;
            std::shared_ptr<Render::Image> mFogOfWarImage;
        };

        typedef std::map<std::pair<int, int>, MapSegment> SegmentMap;
        SegmentMap mExteriorSegments;
        SegmentMap mInteriorSegments;

        Atlas* mAtlas = nullptr;
        std::string mLayer;
        void restoreTile(MapSegment& segment, int x, int y);
        int mMapResolution;

        // the dynamic texture is a bottleneck, so don't set this too high
        static constexpr int sFogOfWarResolution = 32;

        // size of a map segment (for exteriors, 1 cell)
        int mMapWorldSize;


        float mAngle;
        const Misc::Vec2f rotatePoint(const Misc::Vec2f& point, const Misc::Vec2f& center, const float angle) const;

        void requestExteriorMap(const MWWorld::CellStore* cell, MapSegment& segment);
        void requestInteriorMap(const MWWorld::CellStore* cell);

        void setupRenderToTexture(
            int segmentX, int segmentY, float left, float top, const Misc::Vec3d& upVector, float zmin, float zmax);

        Misc::Boundsf mBounds;
        Misc::Vec2f mCenter;
        bool mInterior;

        std::uint8_t getExteriorNeighbourFlags(int cellX, int cellY) const;
    };

}
#endif
