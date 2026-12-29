#ifndef NUMIDIUM_MWRENDER_WORLDSCENE_HPP
#define NUMIDIUM_MWRENDER_WORLDSCENE_HPP

#include "../mwworld/ptr.hpp"
#include "interiorscene.hpp"

#include <map>
#include <osg/Vec4f>
#include <set>

namespace osg
{
    class Camera;
    class Group;
}

namespace SceneUtil
{
    class Placement;
    class PlacementSource;
}

namespace MWRender
{
    // Live cell adapter for worlds managed by Objects.
    class WorldScene
    {
        struct Entry;
        InteriorPresenter& mPresenter;
        osg::Camera& mCamera;
        Resource::ResourceSystem& mResources;
        std::set<const MWWorld::CellStore*> mCells;
        std::map<const MWWorld::LiveCellRefBase*, std::unique_ptr<Entry>> mEntries;
        std::shared_ptr<InteriorLayer> mLayer;
        std::shared_ptr<SceneUtil::PlacementSource> mActorSource;
        std::uint32_t mNextId = 0;
        bool mDirty = false;

    public:
        WorldScene(InteriorPresenter& presenter, osg::Camera& camera, Resource::ResourceSystem& resources);
        ~WorldScene();
        void addCell(const MWWorld::CellStore* cell);
        void removeCell(const MWWorld::CellStore* cell);
        void insert(const MWWorld::Ptr& ptr, const std::string& mesh, bool animated, bool allowLight);
        void insertActor(const MWWorld::Ptr& ptr);
        void remove(const MWWorld::Ptr& ptr);
        void move(const MWWorld::Ptr& old, const MWWorld::Ptr& current);
        bool active() const { return !mCells.empty(); }
        /// True when the presenter is supplying the water surface.
        void update(const Render::CameraView& view, const Render::Perspective& projection, const Render::Color& ambient,
            const Render::Color& sun, const osg::Vec4f& direction, const Render::Color& fog, float fogStart,
            float fogEnd, const std::shared_ptr<SceneUtil::Placement>& player, ExteriorFrame exterior);
    };
}

#endif
