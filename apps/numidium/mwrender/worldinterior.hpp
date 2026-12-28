#ifndef NUMIDIUM_MWRENDER_WORLDINTERIOR_HPP
#define NUMIDIUM_MWRENDER_WORLDINTERIOR_HPP

#include "../mwworld/ptr.hpp"
#include "interiorscene.hpp"

#include <map>
#include <osg/Vec4f>

namespace osg
{
    class Camera;
}

namespace MWRender
{
    // Live cell adapter for worlds managed by Objects. The world keeps its existing
    // animation, picking and auxiliary cameras throughout the renderer migration.
    class WorldInterior
    {
        struct Entry;
        InteriorPresenter& mPresenter;
        osg::Camera& mCamera;
        Resource::ResourceSystem& mResources;
        const MWWorld::CellStore* mCell = nullptr;
        std::map<const MWWorld::LiveCellRefBase*, std::unique_ptr<Entry>> mEntries;
        std::shared_ptr<InteriorLayer> mLayer;
        std::uint32_t mNextId = 0;
        bool mDirty = false;

    public:
        WorldInterior(InteriorPresenter& presenter, osg::Camera& camera, Resource::ResourceSystem& resources);
        ~WorldInterior();
        void addCell(const MWWorld::CellStore* cell);
        void removeCell(const MWWorld::CellStore* cell);
        void insert(const MWWorld::Ptr& ptr, const std::string& mesh, bool animated, bool allowLight);
        void insertActor(const MWWorld::Ptr& ptr);
        void remove(const MWWorld::Ptr& ptr);
        void move(const MWWorld::Ptr& old, const MWWorld::Ptr& current);
        bool active() const { return mCell != nullptr; }
        void update(const Render::CameraView& view, const Render::Perspective& projection, const Render::Color& ambient,
            const Render::Color& sun, const osg::Vec4f& direction, const Render::Color& fog, float fogStart,
            float fogEnd, osg::Texture* depth, osg::Group* player);
    };
}

#endif
