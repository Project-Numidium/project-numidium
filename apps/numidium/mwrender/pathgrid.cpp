#include "pathgrid.hpp"
#include <components/misc/vector.hpp>

#include <cassert>


#include <components/debug/debuglog.hpp>
#include <components/esm3/loadpgrd.hpp>
#include <components/misc/coordinateconverter.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/world.hpp" // these includes can be removed once the static-hack is gone

#include "../mwmechanics/pathfinding.hpp"
#include "../mwworld/cellstore.hpp"
#include "../mwworld/esmstore.hpp"

#include "vismask.hpp"

namespace MWRender
{

    Pathgrid::Pathgrid(std::shared_ptr<Render::DebugOverlay> root)
        : mPathgridEnabled(false)
        , mOverlay(std::move(root))
    {
    }

    Pathgrid::~Pathgrid()
    {
        if (mPathgridEnabled)
        {
            try
            {
                togglePathgrid();
            }
            catch (std::exception& e)
            {
                Log(Debug::Error) << "Failed to destroy pathgrid: " << e.what();
            }
        }
    }

    bool Pathgrid::toggleRenderMode(int mode)
    {
        switch (mode)
        {
            case Render_Pathgrid:
                togglePathgrid();
                return mPathgridEnabled;
            default:
                return false;
        }
    }

    void Pathgrid::addCell(const MWWorld::CellStore* store)
    {
        mActiveCells.push_back(store);
        if (mPathgridEnabled)
            enableCellPathgrid(store);
    }

    void Pathgrid::removeCell(const MWWorld::CellStore* store)
    {
        mActiveCells.erase(std::remove(mActiveCells.begin(), mActiveCells.end(), store), mActiveCells.end());
        if (mPathgridEnabled)
            disableCellPathgrid(store);
    }

    void Pathgrid::togglePathgrid()
    {
        mPathgridEnabled = !mPathgridEnabled;
        if (mPathgridEnabled)
        {
            for (const MWWorld::CellStore* cell : mActiveCells)
            {
                enableCellPathgrid(cell);
            }
        }
        else
        {
            // remove path grid meshes from already loaded cells
            for (const MWWorld::CellStore* cell : mActiveCells)
            {
                disableCellPathgrid(cell);
            }

        }
    }

    void Pathgrid::enableCellPathgrid(const MWWorld::CellStore* store)
    {
        MWBase::World* world = MWBase::Environment::get().getWorld();

        const ESM::Pathgrid* pathgrid = world->getStore().get<ESM::Pathgrid>().search(*store->getCell());
        if (!pathgrid)
            return;

        Misc::Vec3f cellPathGridPos(0, 0, 0);
        Misc::makeCoordinateConverter(*store->getCell()).toWorld(cellPathGridPos);

        auto batch = std::make_shared<Render::DebugGeometry>();
        std::vector<Render::DebugVertex> points;
        for (const auto& point : pathgrid->mPoints)
        {
            const glm::vec3 pos(
                cellPathGridPos.x() + point.mX, cellPathGridPos.y() + point.mY, cellPathGridPos.z() + point.mZ + 10.f);
            points.push_back({ pos, { 1.f, .35f, .1f, 1.f } });
            batch->marker(points.back(), 10.f);
        }
        for (const auto& edge : pathgrid->mEdges)
            if (edge.mV0 < points.size() && edge.mV1 < points.size())
                batch->line(points[edge.mV0], points[edge.mV1]);
        disableCellPathgrid(store);
        mOverlay->insert(batch);
        mCells.emplace(store, std::move(batch));
    }

    void Pathgrid::disableCellPathgrid(const MWWorld::CellStore* store)
    {
        if (auto node = mCells.extract(store); !node.empty())
            mOverlay->erase(node.mapped());
    }
}
