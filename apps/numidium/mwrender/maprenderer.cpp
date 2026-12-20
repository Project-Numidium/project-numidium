#include "maprenderer.hpp"

#include "atlas.hpp"
#include "globalmap.hpp"
#include "localmap.hpp"

#include "../mwworld/cellstore.hpp"

#include <components/debug/debuglog.hpp>

#include <osg/Group>

namespace MWRender
{
    MapRenderer::MapRenderer(LocalMap& local, std::shared_ptr<SceneUtil::WorkQueue> queue)
        : mLocal(local)
        , mQueue(std::move(queue))
    {
    }

    MapRenderer::~MapRenderer()
    {
        clear();
    }

    void MapRenderer::openAtlas(const std::filesystem::path& file)
    {
        if (mAtlas)
            clear();
        try
        {
            mAtlas = std::make_unique<Atlas>(file);
            mLocal.setAtlas(mAtlas.get(), mCell && !mCell->isExterior() ? mCell->getNameId() : std::string_view{});
        }
        catch (const std::exception& e)
        {
            Log(Debug::Warning) << "Cannot open map exploration: " << e.what();
            mLocal.setAtlas(nullptr, {});
            mAtlas.reset();
        }
    }

    void MapRenderer::configure(std::string_view palette, int pixelsPerCell)
    {
        if (mWorld)
            return;
        auto world = std::make_unique<GlobalMap>(mLocal.getRoot(), mQueue);
        world->render(palette, pixelsPerCell);
        mWorld = std::move(world);
        ++mRevision;
        if (mAtlas)
        {
            try
            {
                mAtlas->restore(*mWorld);
            }
            catch (const std::exception& e)
            {
                Log(Debug::Warning) << "Cannot restore map overlay: " << e.what();
            }
        }
    }

    void MapRenderer::flush(bool force)
    {
        if (!mAtlas || !mWorld)
            return;
        try
        {
            mAtlas->flush(*mWorld, force);
        }
        catch (const std::exception& e)
        {
            Log(Debug::Warning) << "Cannot save map exploration: " << e.what();
        }
    }

    void MapRenderer::clear()
    {
        flush(true);
        mLocal.setAtlas(nullptr, {});
        mAtlas.reset();
        mWorld.reset();
        mCell = nullptr;
        mFog = true;
        ++mRevision;
    }

    void MapRenderer::setCell(const MWWorld::Cell& cell)
    {
        if (mCell != &cell)
        {
            mCell = &cell;
            ++mRevision;
        }
    }

    void MapRenderer::update(osg::Vec2f position, osg::Vec2f direction)
    {
        mPosition = position;
        mDirection = direction;
        if (mWorld)
            mWorld->cleanupCameras();
        flush(false);
    }

    void MapRenderer::explore(int x, int y)
    {
        if (!mWorld || !mCell || !mCell->isExterior())
            return;
        mWorld->exploreCell(x, y, mLocal);
        if (mAtlas)
            mAtlas->explored();
    }

    void MapRenderer::visit(int x, int y, const std::string& name)
    {
        if (!mAtlas || mAtlas->locations().contains({ x, y }))
            return;
        ++mRevision;
        try
        {
            mAtlas->visit(x, y, name);
        }
        catch (const std::exception& e)
        {
            Log(Debug::Warning) << "Cannot save map location: " << e.what();
        }
    }
}
