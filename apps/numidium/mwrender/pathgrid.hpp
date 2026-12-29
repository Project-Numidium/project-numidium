#ifndef GAME_RENDER_MWSCENE_H
#define GAME_RENDER_MWSCENE_H

#include <components/render/debuggeometry.hpp>
#include <utility>

#include <map>
#include <vector>


namespace ESM
{
    struct Pathgrid;
}


namespace MWWorld
{
    class Ptr;
    class CellStore;
}

namespace MWRender
{
    class Pathgrid
    {
        bool mPathgridEnabled;

        void togglePathgrid();

        typedef std::vector<const MWWorld::CellStore*> CellList;
        CellList mActiveCells;

        std::shared_ptr<Render::DebugOverlay> mOverlay;

        std::map<const MWWorld::CellStore*, std::shared_ptr<const Render::DebugGeometry>> mCells;

        void enableCellPathgrid(const MWWorld::CellStore* store);
        void disableCellPathgrid(const MWWorld::CellStore* store);

    public:
        Pathgrid(std::shared_ptr<Render::DebugOverlay> root);
        ~Pathgrid();
        bool toggleRenderMode(int mode);

        void addCell(const MWWorld::CellStore* store);
        void removeCell(const MWWorld::CellStore* store);
    };

}

#endif
