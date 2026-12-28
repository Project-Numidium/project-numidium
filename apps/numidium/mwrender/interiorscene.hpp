#ifndef NUMIDIUM_MWRENDER_INTERIORSCENE_HPP
#define NUMIDIUM_MWRENDER_INTERIORSCENE_HPP

#include <components/physics/types.hpp>
#include <components/render/scene.hpp>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

namespace osg
{
    class Camera;
    class Group;
    class Image;
    class Node;
}
namespace SceneUtil
{
    class FrameLoop;
}
namespace Physics
{
    class Scene;
}
namespace Resource
{
    class ResourceSystem;
}
namespace EsmLoader
{
    struct CellContent;
    struct Interior;
}

namespace Terrain
{
    class QuadTreeWorld;
}

namespace MWRender
{
    struct ExteriorFrame
    {
        Terrain::QuadTreeWorld* mTerrain = nullptr;
        std::vector<osg::Group*> mWeather;
        bool mSkyEnabled = false;
        osg::Node* mAtmosphere = nullptr;
        osg::Node* mClouds = nullptr;
        Render::Color mSunSpecular{}, mSunDirection{}, mSunDisc{};
        osg::Group* mStars = nullptr;
        float mStarOpacity = 0;
        const osg::Image* mSurface = nullptr;
        float mSurfaceAlpha = 0;
        float mSurfaceScale = 0;
        std::string_view mCloudMap, mNextCloudMap;
        Render::Color mSky{}, mCloudTint{};
        float mCloudBlend = 0;
        float mCloudOffset = 0;
        std::array<float, 4> mCloudRotation{ 1, 0, 1, 0 };
        std::span<const std::array<float, 3>> mRipples;
        float mWaterHeight = 0;
        float mWind = 0;
        float mRain = 0;
        bool mUnderwater = false;
        bool mVisibleWater = false;
        double mTime = 0;
    };

    // The active world owns this layer. A presenter only observes it while it is attached.
    class InteriorLayer
    {
    public:
        virtual ~InteriorLayer() = default;
        virtual bool hasModel(std::uint32_t id) const = 0;
        virtual void update(std::uint32_t id, bool enabled, const Physics::Transform& transform, float scale = 0) = 0;
        virtual void updateParts(std::uint32_t id, std::span<const Physics::RigidState> parts) = 0;
        virtual void setCamera(const Render::CameraView& view, const Render::Perspective& projection) = 0;
        virtual void updateGrid(Resource::ResourceSystem& resources, const EsmLoader::CellContent& cell,
            const EsmLoader::Interior& lighting, std::string_view normalSuffix)
            = 0;
        virtual void setExterior(osg::Camera& camera, const ExteriorFrame& frame, const EsmLoader::Interior& lighting)
            = 0;
        virtual void drawCollision(const Physics::Scene& scene) = 0;
        virtual void setActors(osg::Camera& camera, std::span<osg::Group* const> roots) = 0;
    };

    class InteriorPresenter
    {
    public:
        virtual ~InteriorPresenter() = default;
        virtual std::shared_ptr<InteriorLayer> prepareInterior(Resource::ResourceSystem& resources,
            const EsmLoader::CellContent& cell, const EsmLoader::Interior& interior, std::string_view normalSuffix)
            = 0;
        virtual void setEffects(osg::Camera& camera, std::span<osg::Group* const> effects) = 0;
        virtual void showInterior(const std::shared_ptr<InteriorLayer>& layer) = 0;
    };

    // Owns one camera attachment. Preparation never exposes a partial scene to traversal.
    class InteriorScene
    {
    public:
        InteriorScene(SceneUtil::FrameLoop& viewer, Resource::ResourceSystem& resources,
            const EsmLoader::CellContent& cell, const EsmLoader::Interior& interior, std::string_view normalMapPattern);
        ~InteriorScene();
        void attach();
        osg::Group& actorRoot();
        void drawCollision(const Physics::Scene& scene);
        void update(std::uint32_t id, bool enabled, const Physics::Transform& transform);
        void updateParts(std::uint32_t id, std::span<const Physics::RigidState> parts);
        void setCamera(const Render::CameraView& view, Render::Perspective projection);

    private:
        struct Impl;
        std::unique_ptr<Impl> mImpl;
    };
}

#endif
