#ifndef NUMIDIUM_MWRENDER_RENDERINGMANAGER_H
#define NUMIDIUM_MWRENDER_RENDERINGMANAGER_H

#include "objects.hpp"
#include "renderinginterface.hpp"
#include "rendermode.hpp"
#include <components/misc/bounds.hpp>
#include <components/misc/rotation.hpp>
#include <components/render/debuggeometry.hpp>

#include <components/render/scene.hpp>
#include <components/settings/settings.hpp>
#include <components/vfs/pathutil.hpp>


#include <deque>
#include <map>
#include <memory>
#include <span>
#include <unordered_map>
#include <vector>


namespace Resource
{
    class ResourceSystem;
}

namespace SceneUtil
{
    class Placement;
    class PlacementSource;
    class FrameLoop;
}

namespace ESM
{
    struct Cell;
    struct FormId;
    using RefNum = FormId;
}

namespace Terrain
{
    struct PageView;
    class World;
}

namespace Fallback
{
    class Map;
}

namespace SceneUtil
{
    class WorkQueue;
    class UnrefQueue;
}

namespace DetourNavigator
{
    struct Navigator;
    struct Settings;
    struct AgentBounds;
}

namespace MWWorld
{
    class GroundcoverStore;
    class Cell;
    class WeatherStore;
}

namespace Render
{
    struct Perspective;
}

namespace MWRender
{

    class EffectManager;
    class EffectModel;
    class ScreenshotManager;
    class FogManager;
    class SkyManager;
    class NpcAnimation;
    class Pathgrid;
    class Camera;
    class Water;
    class TerrainStorage;
    class LandManager;
    class NavMesh;
    class ActorsPaths;
    class RecastMesh;
    class ObjectPaging;
    class Groundcover;
    class PostProcessor;
    class PreviewScene;
    struct ViewSettings;
    class InventoryPreview;
    class RaceSelectionPreview;
    class LocalMap;

    class RenderingManager : public MWRender::RenderingInterface
    {
    public:
        RenderingManager(SceneUtil::FrameLoop* viewer, std::shared_ptr<Render::DebugOverlay> rootNode,
            Resource::ResourceSystem* resourceSystem, const std::shared_ptr<SceneUtil::WorkQueue>& workQueue,
            DetourNavigator::Navigator& navigator, const MWWorld::GroundcoverStore& groundcoverStore,
            SceneUtil::UnrefQueue& unrefQueue);
        ~RenderingManager();

        MWRender::Objects& getObjects() override;

        Resource::ResourceSystem* getResourceSystem();

        void updatePreview(PreviewScene& scene);
        void updatePreview(PreviewScene& scene, const ViewSettings& settings, double time);
        std::unique_ptr<PreviewScene> createPreviewScene(int width, int height, const MWWorld::Ptr& actor);
        std::unique_ptr<InventoryPreview> createInventoryPreview(const MWWorld::Ptr& character);
        std::unique_ptr<RaceSelectionPreview> createRaceSelectionPreview();
        std::unique_ptr<LocalMap> createLocalMap();

        const std::shared_ptr<SceneUtil::WorkQueue>& getWorkQueue() const;
        Terrain::World* getTerrain();
        bool usesDistantTerrain() const { return mDistantTerrain; }
        bool terrainSettingsChanged() const;
        void reconfigureTerrain();

        void preloadCommonAssets(const MWWorld::WeatherStore&);

        double getReferenceTime() const;
        double getElapsedFrameTime() const;

        void setNightEyeFactor(float factor);

        void setAmbientColour(const Misc::Vec4f& colour);

        int skyGetMasserPhase() const;
        int skyGetSecundaPhase() const;
        void skySetMoonColour(bool red);

        const Misc::Vec4f& getSunLightPosition() const;
        void setSunDirection(const Misc::Vec3f& direction);
        void setSunColour(const Misc::Vec4f& diffuse, const Misc::Vec4f& specular, float sunVis);

        void configureAmbient(const MWWorld::Cell& cell);
        void configureFog(const MWWorld::Cell& cell);
        void configureFog(
            float fogDepth, float underwaterFog, float dlFactor, float dlOffset, const Misc::Vec4f& colour);

        void addCell(const MWWorld::CellStore* store);
        void removeCell(const MWWorld::CellStore* store);

        void enableTerrain(bool enable, ESM::RefId worldspace);

        void updatePtr(const MWWorld::Ptr& old, const MWWorld::Ptr& updated);

        void rotateObject(const MWWorld::Ptr& ptr, const Misc::Rotation& rot);
        void moveObject(const MWWorld::Ptr& ptr, const Misc::Vec3f& pos);
        void scaleObject(const MWWorld::Ptr& ptr, const Misc::Vec3f& scale);

        void removeObject(const MWWorld::Ptr& ptr);

        void setWaterEnabled(bool enabled);
        void setWaterHeight(float level);

        /// Take a screenshot of w*h, not including the GUI, encoded as JPEG. Empty on failure.
        std::vector<char> screenshot(int w, int h);

        struct RayResult
        {
            bool mHit;
            Misc::Vec3f mHitNormalWorld;
            Misc::Vec3f mHitPointWorld;
            MWWorld::Ptr mHitObject;
            ESM::RefNum mHitRefnum;
            float mRatio;
        };

        using RayFilter = std::function<bool(const MWWorld::Ptr&)>;
        RayResult castRay(const Misc::Vec3f& origin, const Misc::Vec3f& dest, bool ignorePlayer,
            bool ignoreActors = false, bool ignoreTerrain = false, std::span<const MWWorld::Ptr> ignoreList = {},
            const RayFilter& filter = {});

        /// Return the object under the mouse cursor / crosshair position, given by nX and nY normalized screen
        /// coordinates, where (0,0) is the top left corner.
        RayResult castCameraToViewportRay(const float nX, const float nY, float maxDistance, bool ignorePlayer,
            bool ignoreActors = false, bool ignoreTerrain = false);

        /// Get the bounding box of the object's scene graph, leaving out nodes in ignoreMask. Invalid if the object
        /// is not in the scene.
        Misc::Boundsf getObjectBounds(const MWWorld::Ptr& ptr, unsigned int ignoreMask) const;

        void setSkyEnabled(bool enabled);

        bool toggleRenderMode(RenderMode mode);

        SkyManager* getSkyManager();

        std::shared_ptr<EffectModel> createEffectModel(
            VFS::Path::NormalizedView path, std::string_view texture, bool spin);
        void spawnEffect(VFS::Path::NormalizedView model, std::string_view texture, const Misc::Vec3f& worldPosition,
            float scale = 1.f, bool isMagicVFX = true, bool useAmbientLight = true, std::string_view effectId = {},
            bool loop = false);

        void removeEffect(std::string_view effectId);

        /// Clear all savegame-specific data
        void clear();

        /// Clear all worldspace-specific data
        void notifyWorldSpaceChanged();

        void update(float dt, bool paused);

        Animation* getAnimation(const MWWorld::Ptr& ptr);
        const Animation* getAnimation(const MWWorld::ConstPtr& ptr) const;

        PostProcessor* getPostProcessor();

        void addWaterRippleEmitter(const MWWorld::Ptr& ptr);
        void removeWaterRippleEmitter(const MWWorld::Ptr& ptr);
        void emitWaterRipple(const Misc::Vec3f& pos);

        void updatePlayerPtr(const MWWorld::Ptr& ptr);

        void removePlayer(const MWWorld::Ptr& player);
        void setupPlayer(const MWWorld::Ptr& player);
        void renderPlayer(const MWWorld::Ptr& player);

        void rebuildPtr(const MWWorld::Ptr& ptr);

        void processChangedSettings(const Settings::CategorySettingVector& settings);

        float getNearClipDistance() const { return mNearClip; }
        float getViewDistance() const { return mViewDistance; }

        void setViewDistance(float distance, bool delay = false);

        float getTerrainHeightAt(const Misc::Vec3f& pos, ESM::RefId worldspace);

        // camera stuff
        Camera* getCamera() { return mCamera.get(); }

        /// temporarily override the field of view with given value.
        void overrideFieldOfView(float val);
        void setFieldOfView(float val);
        float getFieldOfView() const;
        /// reset a previous overrideFieldOfView() call, i.e. revert to field of view specified in the settings file.
        void resetFieldOfView();

        Misc::Vec3f getHalfExtents(const MWWorld::ConstPtr& object) const;

        // Return local bounding box. Safe to be called in parallel with cull thread.
        Misc::Boundsf getCullSafeBoundingBox(const MWWorld::Ptr& ptr) const;

        void exportSceneGraph(const MWWorld::Ptr& ptr, const std::filesystem::path& filename);

        LandManager* getLandManager() const;

        bool toggleBorders();

        void updateActorPath(const MWWorld::ConstPtr& actor, const std::deque<Misc::Vec3f>& path,
            const DetourNavigator::AgentBounds& agentBounds, const Misc::Vec3f& start, const Misc::Vec3f& end) const;

        void removeActorPath(const MWWorld::ConstPtr& actor) const;

        void setNavMeshNumber(const std::size_t value);

        void setActiveGrid(const Misc::Vec4i& grid);

        bool pagingEnableObject(int type, const MWWorld::ConstPtr& ptr, bool enabled);
        void pagingBlacklistObject(int type, const MWWorld::ConstPtr& ptr);
        bool pagingUnlockCache();
        void getPagedRefnums(const Misc::Vec4i& activeGrid, std::vector<ESM::RefNum>& out);

        void updateProjectionMatrix();

        void setNavMeshMode(Settings::NavMeshRenderMode value);

        void setProjectionOffset(const Misc::Vec2f& offset)
        {
            mProjectionOffset = offset;
            mUpdateProjectionMatrix = true;
        }
        Misc::Vec2f getProjectionOffset() const { return mProjectionOffset; }
        Render::Perspective getPerspective() const;

    private:
        void updateTextureFiltering();
        void updateAmbient();
        struct WorldspaceChunkMgr
        {
            std::unique_ptr<Terrain::World> mTerrain;
            std::unique_ptr<ObjectPaging> mObjectPaging;
            std::unique_ptr<Groundcover> mGroundcover;
        };

        float terrainViewDistance() const;
        void configureTerrain(WorldspaceChunkMgr& chunks);
        WorldspaceChunkMgr& getWorldspaceChunkMgr(ESM::RefId worldspace);

        void reportStats() const;

        void updateNavMesh();

        void updateRecastMesh();

        std::unique_ptr<Terrain::PageView> mQueryPages;

        SceneUtil::FrameLoop* mViewer;
        std::shared_ptr<Render::DebugOverlay> mDebugOverlay;
        Resource::ResourceSystem* mResourceSystem;

        std::shared_ptr<SceneUtil::WorkQueue> mWorkQueue;

        Misc::Vec4f mSunDirection{ 0, 0, 1, 0 };
        Misc::Vec4f mSunDiffuse{ 0, 0, 0, 1 };
        Render::Color mSunSpecular{};
        Render::Color mSceneAmbient{};

        DetourNavigator::Navigator& mNavigator;
        std::unique_ptr<NavMesh> mNavMesh;
        std::size_t mNavMeshNumber = 0;
        std::unique_ptr<ActorsPaths> mActorsPaths;
        std::unique_ptr<RecastMesh> mRecastMesh;
        std::unique_ptr<Pathgrid> mPathgrid;
        std::unique_ptr<Objects> mObjects;
        std::unique_ptr<Water> mWater;
        // Lazy worldspaces must use the applied values even while an options edit is pending.
        bool mDistantTerrain;
        bool mPageObjects;
        bool mPageActiveGrid;
        float mPagingMinSize;
        std::unordered_map<ESM::RefId, WorldspaceChunkMgr> mWorldspaceChunks;
        Terrain::World* mTerrain;
        std::unique_ptr<TerrainStorage> mTerrainStorage;
        ObjectPaging* mObjectPaging;
        std::unique_ptr<SkyManager> mSky;
        std::unique_ptr<FogManager> mFog;
        std::unique_ptr<ScreenshotManager> mScreenshotManager;
        std::unique_ptr<EffectManager> mEffectManager;
        std::shared_ptr<SceneUtil::PlacementSource> mEffectSource;
        std::unique_ptr<PostProcessor> mPostProcessor;
        std::unique_ptr<NpcAnimation> mPlayerAnimation;
        std::shared_ptr<SceneUtil::Placement> mPlayerNode;
        std::unique_ptr<Camera> mCamera;

        bool mWireframe = false;

        Misc::Vec4f mAmbientColor;
        float mNightEyeFactor;

        float mNearClip;
        float mViewDistance;
        bool mFieldOfViewOverridden;
        float mFieldOfViewOverride;
        float mFieldOfView;
        bool mUpdateProjectionMatrix = false;
        Misc::Vec2f mProjectionOffset;
        const MWWorld::GroundcoverStore& mGroundCoverStore;

        void operator=(const RenderingManager&);
        RenderingManager(const RenderingManager&);
    };

}

#endif
