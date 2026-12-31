#include "vsgscene.hpp"

#include "../mwluav2/presentation.hpp"
#include "vsgactors.hpp"
#include "vsgbounce.hpp"
#include "vsgeffects.hpp"
#include "vsgexterior.hpp"
#include "vsglighting.hpp"
#include "vsgmodels.hpp"
#include "vsgwindow.hpp"

#include <components/debug/debuglog.hpp>
#include <components/esmloader/staticinterior.hpp>
#include <components/luav2/bundle.hpp>
#include <components/luav2/runtime.hpp>
#include <components/misc/convert.hpp>
#include <components/misc/pathhelpers.hpp>
#include <components/misc/strings/algorithm.hpp>
#include <components/physics/worldqueries.hpp>
#include <components/render/hierarchy.hpp>
#include <components/resource/niffilemanager.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/settings/values.hpp>
#include <components/toutf8/toutf8.hpp>
#include <components/vfs/manager.hpp>
#include <components/vfs/registerarchives.hpp>
#include <cstdlib>
#include <cstring>
#include <unordered_map>

#include <SDL3/SDL.h>
#include <vsg/app/Window.h>
#include <vsg/maths/transform.h>
#include <vsg/nodes/MatrixTransform.h>

#include <algorithm>
#include <numbers>
#include <sstream>

namespace MWRender
{
    namespace
    {
        struct Projection final : vsg::Inherit<vsg::Perspective, Projection>
        {
            vsg::dvec3 mOffset{}, mJitter{};
            vsg::dmat4 transform() const override
            {
                return vsg::translate(mOffset + mJitter) * vsg::Perspective::transform();
            }
        };

        struct Preview
        {
            Render::Perspective mProjection{};
            std::string mNormalSuffix;
            vsg::dvec3 mEye;
            double mYaw = 0;
            double mPitch = 0;

            Render::CameraView view() const
            {
                const double x = std::sin(mYaw), y = std::cos(mYaw);
                const double c = std::cos(mPitch), s = std::sin(mPitch);
                return { { mEye.x, mEye.y, mEye.z }, { x * c, y * c, -s }, { x * s, y * s, c } };
            }

            void overridePose(const std::string& pose)
            {
                std::istringstream stream(pose);
                stream.imbue(std::locale::classic());
                char a, b, c, d, e;
                auto& fov = mProjection.mVerticalFovDegrees;
                if (!(stream >> mEye.x >> a >> mEye.y >> b >> mEye.z >> c >> mYaw >> d >> mPitch >> e >> fov)
                    || a != ',' || b != ',' || c != ',' || d != ',' || e != ',' || !(stream >> std::ws).eof()
                    || !(fov > 0 && fov < 180) || std::abs(mPitch) >= std::numbers::pi / 2 || !std::isfinite(mEye.x)
                    || !std::isfinite(mEye.y) || !std::isfinite(mEye.z) || !std::isfinite(mYaw)
                    || !std::isfinite(mPitch))
                    throw std::invalid_argument("Expected --vsg-camera=x,y,z,yaw,pitch,verticalFov");
            }
        };

        Preview previewCamera(const EsmLoader::WorldContent& world, const VsgOptions& options, VkExtent2D extent)
        {
            Preview preview;
            auto start = world.mEntry.value_or(world.mDoorPosition);
            double height = 110;
            if (const auto* rules = LuaV2::sessionRules(world.mRecords))
            {
                LuaV2::Runtime runtime(LuaV2::Role::Client, std::make_shared<LuaV2::Bundle>());
                runtime.withState([&](lua_State* lua) {
                    using namespace LuaUtil::Binding;
                    StackGuard guard(lua);
                    auto settings = LuaV2::loadPresentation(lua, world.mRecords);
                    preview.mNormalSuffix = settings.mNormalMapPattern;
                    preview.mProjection = settings.mProjection;
                    if (!options.mCamera.empty())
                        return;

                    loadText(lua, rules->mSource, rules->mPath.c_str());
                    call(lua, 0, 1);
                    lua_rawgetfield(lua, -1, "StartingCell");
                    if (Misc::StringUtils::ciEqual(checkString(lua, -1), world.mCellName))
                    {
                        rules->pushFunction(lua, "Start");
                        pushString(lua, world.mCellName);
                        call(lua, 1, 3);
                        const auto marker = world.markerTransform(checkString(lua, -2));
                        if (!marker)
                            throw std::runtime_error("Missing session start marker");
                        start = *marker;
                    }
                    settings.mCamera.push(lua);
                    lua_pushnumber(lua, start.rot[2]);
                    lua_pushnumber(lua, start.rot[0]);
                    call(lua, 2, 3);
                    height = checkNumber(lua, -3);
                    preview.mYaw = checkNumber(lua, -2);
                    preview.mPitch = checkNumber(lua, -1);
                });
            }
            else
            {
                const auto& camera = Settings::camera();
                preview.mProjection = { camera.mFieldOfView, camera.mNearClip, camera.mViewingDistance, 0, 0, {} };
                preview.mYaw = start.rot[2];
                preview.mPitch = start.rot[0];
            }
            preview.mProjection.mWidth = static_cast<int>(extent.width);
            preview.mProjection.mHeight = static_cast<int>(extent.height);
            preview.mEye = { start.pos[0], start.pos[1], start.pos[2] + height };
            if (!options.mCamera.empty())
                preview.overridePose(options.mCamera);
            Log(Debug::Info) << "VSG camera: " << preview.mEye.x << ',' << preview.mEye.y << ',' << preview.mEye.z
                             << ',' << preview.mYaw << ',' << preview.mPitch << ','
                             << preview.mProjection.mVerticalFovDegrees;
            return preview;
        }

        vsg::dvec3 vector(const std::array<double, 3>& value)
        {
            return { value[0], value[1], value[2] };
        }

        vsg::vec4 color(const Render::Color& value)
        {
            return { value[0], value[1], value[2], value[3] };
        }
    }

    struct VsgScene::Impl
    {
        Resource::ImageManager* mImages = nullptr;
        const VFS::Manager* mVfs = nullptr;
        std::unique_ptr<VsgBounce> mBounce;
        VsgEffects mEffects;
        bool mSupportsHdr = false;
        std::unique_ptr<VsgExterior> mExterior;
        std::optional<vsg::dvec3> mPageAnchor;
        std::unique_ptr<VsgModels> mModels;
        std::unique_ptr<VsgActors> mActors, mWeather, mTransient;
        std::shared_ptr<Render::SceneSource> mActorSource, mWeatherSource, mEffectSource;
        bool mStars = false;
        float mStarOpacity = 0;
        vsg::ref_ptr<vsg::Group> mTransientRoot = vsg::Group::create();
        std::vector<std::pair<vsg::dvec4, vsg::vec4>> mEffectLights;
        struct PlacedLight
        {
            Render::LightAnimation mAnimation;
            glm::dquat mRotation;
            Render::LightOverride mAuthored;
            const Render::LightOverride* mSpot = nullptr;
            bool mEnabled = true;
        };
        std::unordered_map<std::uint32_t, size_t> mLightIndices;
        std::vector<PlacedLight> mPlacedLights;
        Render::VisibleLights mVisibleLights;
        std::shared_ptr<const Render::LightOverrides> mOverrides;
        bool mSpotShadows = false;
        std::span<const Render::ViewLight> mSelectedLights;
        bool mReportedClusters = false;
        double mSimulationTime = 0.;
        vsg::ref_ptr<vsg::MatrixTransform> mSkyTransform;
        vsg::ref_ptr<vsg::Group> mRoot = vsg::Group::create();
        vsg::ref_ptr<Projection> mProjection = Projection::create();
        bool mDebug = std::getenv("NUMIDIUM_DEBUG_COLLISION") != nullptr;
        Render::DebugGeometry mGeometry;
        vsg::ref_ptr<Projection> mHandsProjection = Projection::create();
        unsigned mSample = 0;
        bool mGridChanged = false;
        bool mIndirect = false;
        bool mOutside = false;
        bool mPaged = false;
        PFN_vkCmdDrawIndexedIndirectCountKHR mDrawCount = nullptr;
        vsg::ref_ptr<vsg::Group> mPageCompute;
        vsg::ref_ptr<vsg::Group> mCompute = vsg::Group::create();
        vsg::ref_ptr<vsg::Camera> mCamera;
        vsg::ref_ptr<vsg::LookAt> mLook = vsg::LookAt::create();
        vsg::ref_ptr<vsg::vec4Array> mLights = vsg::vec4Array::create(lightingVectors, vsg::vec4{});
        Preview mPreview;
        EsmLoader::Interior mRoom;

        Impl() = default;
        Impl(const VsgOptions& options, VkExtent2D extent, VkFormat format)
        {
            if (options.mContent.empty())
                throw std::invalid_argument("An interior preview requires game content");
            VFS::Manager vfs;
            Files::Collections files(options.mData);
            ToUTF8::StatelessUtf8Encoder encoder(ToUTF8::calculateEncoding(options.mEncoding));
            VFS::registerArchives(
                &vfs, files, options.mArchives, true, Settings::general().mIgnoredDataNames, &encoder);
            std::vector<std::filesystem::path> paths;
            for (const auto& name : options.mContent)
                paths.push_back(files.getCollection(Misc::getFileExtension(name)).getPath(name));
            const auto world = EsmLoader::loadWorldContent(paths, options.mCell);
            auto scene = EsmLoader::describeStaticInterior(world, Settings::camera().mViewingDistance);
            mPreview = previewCamera(world, options, extent);
            Resource::NifFileManager meshes(&vfs, &encoder);
            init(vfs, meshes, world.mCellName, scene.mModels, std::move(scene.mLighting), mPreview.mNormalSuffix,
                extent, format);
            if (mModels->root()->children.empty())
                throw std::runtime_error("No visible interior geometry");
            setProjection(mPreview.mProjection);
            updateView(mPreview.view());
        }

        void setProjection(const Render::Perspective& p)
        {
            mProjection->fieldOfViewY = p.mVerticalFovDegrees;
            mProjection->nearDistance = p.mNear;
            mProjection->farDistance = p.mFar;
            // The window resize handler owns the aspect after the view is compiled.
            if (p.mWidth > 0 && p.mHeight > 0)
                mProjection->mOffset
                    = { 2.0 * p.mPixelOffset[0] / p.mWidth, -2.0 * p.mPixelOffset[1] / p.mHeight, 0.0 };
        }

        void setLighting(EsmLoader::Interior room)
        {
            mRoom = std::move(room);
            std::erase_if(mRoom.mLights,
                [](const auto& source) { return source.mLight.mOffDefault || source.mLight.mRadius <= 0; });
            mLightIndices.clear();
            mOverrides.reset();
            mSpotShadows = false;
            mPlacedLights.clear();
            mPlacedLights.reserve(mRoom.mLights.size());
            for (const auto& source : mRoom.mLights)
            {
                mLightIndices.emplace(source.mId, mPlacedLights.size());
                mPlacedLights.push_back({ Render::LightAnimation(source.mLight, source.mId),
                    Misc::Convert::placementRotation(source.mPosition.rot), {} });
                if (source.mConeDegrees > 0 && !source.mLight.mNegative)
                {
                    auto& cone = mPlacedLights.back().mAuthored;
                    const float halfAngle = source.mConeDegrees * std::numbers::pi_v<float> / 360.f;
                    cone.mDirection = { 0, 0, -1 };
                    cone.mOuterCos = std::cos(halfAngle);
                    cone.mInnerCos = std::cos(halfAngle * .7f);
                    cone.mFalloff = source.mFalloff;
                    cone.mCastShadows = source.mCastShadows;
                }
            }
            // Resolve after all insertions so pointers into the placement array stay stable.
            resolveLights(nullptr);
        }

        void init(const VFS::Manager& vfs, Resource::NifFileManager& meshes, std::string_view name,
            std::span<const EsmLoader::Placement> placements, EsmLoader::Interior room, std::string_view suffix,
            VkExtent2D extent, VkFormat format)
        {
            mProjection->aspectRatio = double(extent.width) / extent.height;
            mCamera = vsg::Camera::create(
                mProjection, mLook, vsg::ViewportState::create(0, 0, extent.width, extent.height));
            setLighting(std::move(room));
            Log(Debug::Info) << "VSG interior: " << name << ", " << mRoom.mLights.size() << " active lights";
            mLights->properties.dataVariance = vsg::DYNAMIC_DATA;
            auto& data = *mLights;
            data[0] = color(mRoom.mAmbient);
            data[1] = color(mRoom.mDirectional) * mRoom.mDirectionalFade;
            data[3] = color(mRoom.mFog);
            data[3].w = 0;
            const bool srgb = format == VK_FORMAT_B8G8R8A8_SRGB || format == VK_FORMAT_R8G8B8A8_SRGB;
            data[4] = vsg::vec4{ mRoom.mFogNear, mRoom.mFogFar == 0 && mRoom.mFogNear == 0 ? 1e6f : mRoom.mFogFar,
                srgb ? 1.f : 0.f, 0.f };
            mModels = std::make_unique<VsgModels>(
                vfs, meshes, placements, suffix, mLights, mIndirect ? mCamera : nullptr, mImages);
            mCompute->addChild(mModels->compute());
            mRoot->addChild(mModels->root());
            mRoot->addChild(mTransientRoot);
        }

        void updateView(const Render::CameraView& view)
        {
            mLook->eye = vector(view.mEye);
            mLook->center = mLook->eye + vector(view.mForward);
            mLook->up = vector(view.mUp);

            // Standalone interior previews have no gameplay frame or effects pass.
            if (!mVfs)
                updateLights();
        }

        // Resolve game-authored rules once per room or replacement. Holding the
        // immutable table keeps the cached entries valid until the next refresh.
        void resolveLights(std::shared_ptr<const Render::LightOverrides> rules)
        {
            mOverrides = std::move(rules);
            mSpotShadows = false;
            unsigned matches = 0;
            for (size_t i = 0; i < mRoom.mLights.size(); ++i)
            {
                const auto& source = mRoom.mLights[i];
                const auto* rule = mOverrides && !source.mLight.mNegative
                    ? mOverrides->find(source.mModel, source.mRecordId)
                    : nullptr;
                if (!rule)
                    rule = &mPlacedLights[i].mAuthored;
                mPlacedLights[i].mSpot = rule->spot() ? rule : nullptr;
                if (mPlacedLights[i].mSpot)
                {
                    ++matches;
                    mSpotShadows |= rule->mCastShadows;
                }
            }
            if (matches || mOverrides)
                Log(Debug::Verbose) << "VSG spotlight fixtures: " << matches;
        }

        vsg::dvec3 updateLights(const Render::LightingProfile* profile = nullptr)
        {
            const float strength = profile ? profile->mSpotlights : 0.f;
            if (strength > 0 && mOverrides != profile->mLightOverrides)
                resolveLights(profile->mLightOverrides);
            const auto matrix = mLook->transform();
            const double a = vsg::radians(mRoom.mAzimuth), e = vsg::radians(mRoom.mElevation);
            const vsg::dvec3 sun(std::sin(a) * std::cos(e), std::cos(a) * std::cos(e), std::sin(e));
            auto& data = *mLights;
            data[2] = vsg::vec4(matrix * vsg::dvec4(sun, 0.0));
            const auto projection = mProjection->transform();
            const auto& settings = Settings::shaders();
            const bool clustered = settings.mClusteredLighting;
            float multiplier = !clustered && settings.mClassicFalloff ? 1.f : settings.mLightRadiusMultiplier.get();
            if (profile && profile->mLightRadiusScale > 0)
                multiplier = profile->mLightRadiusScale;
            if (profile && !mOutside)
            {
                data[0] = color(mRoom.mAmbient);
                for (unsigned channel = 0; channel < 3; ++channel)
                    data[0][channel] = std::max(data[0][channel], profile->mInteriorFloor) * profile->mInteriorFill;
                data[1] = color(mRoom.mDirectional) * (mRoom.mDirectionalFade * profile->mInteriorFill);
            }
            data[lightingVectors - 1].w = profile ? profile->mQuadraticAttenuation : 0.f;
            mVisibleLights.begin({ multiplier, settings.mMaximumLightDistance, settings.mLightFadeStart },
                projection[0][0], projection[1][1], projection[2][0], projection[2][1], mProjection->farDistance);
            const auto submit = [&](const vsg::dvec3& position, float radius, const vsg::vec4& power,
                                    const Render::LightOverride* spot = nullptr, glm::vec3 axis = {},
                                    vsg::vec3 worldAxis = {}) {
                if (mBounce)
                    mBounce->light(position, radius * multiplier, power / multiplier, spot, worldAxis);
                const auto eye = matrix * vsg::dvec4(position, 1.);
                mVisibleLights.add({ eye.x, eye.y, eye.z }, radius, { power.r, power.g, power.b }, spot, axis);
            };
            for (size_t i = 0; i < mRoom.mLights.size(); ++i)
            {
                auto& state = mPlacedLights[i];
                if (!state.mEnabled)
                    continue;
                const auto& source = mRoom.mLights[i];
                const auto& pos = source.mPosition.pos;
                const auto& light = source.mLight;
                const float intensity = source.mFade * state.mAnimation.sample(mSimulationTime)
                    * (light.mNegative ? -1.f : 1.f);
                if (intensity == 0)
                    continue;
                vsg::dvec3 origin(pos[0], pos[1], pos[2]);
                if (profile && profile->mFlickerMovement > 0)
                {
                    const auto delta = state.mAnimation.displacement(mSimulationTime, profile->mFlickerMovement);
                    origin += vsg::dvec3(delta.x, delta.y, delta.z);
                }
                const auto* spot = strength > 0 ? state.mSpot : nullptr;
                vsg::vec3 worldAxis{};
                glm::vec3 axis{};
                if (spot)
                {
                    const auto offset = state.mRotation * glm::dvec3(spot->mOffset) * double(source.mScale * strength);
                    origin += vsg::dvec3(offset.x, offset.y, offset.z);
                    const auto direction = state.mRotation * glm::dvec3(spot->mDirection);
                    worldAxis = vsg::vec3(float(direction.x), float(direction.y), float(direction.z));
                    const auto eye = matrix * vsg::dvec4(direction.x, direction.y, direction.z, 0.);
                    axis = glm::vec3(eye.x, eye.y, eye.z);
                }
                const float reach = profile && !mOutside ? profile->mInteriorReach : 1.f;
                submit(origin, std::max(16.f, light.mRadius) * reach, color(light.mColor) * intensity, spot, axis,
                    worldAxis);
            }
            for (const auto& [pos, power] : mEffectLights)
                submit(pos.xyz, static_cast<float>(pos.w), power);

            if (mBounce && profile)
            {
                const auto sky = mOutside && mExterior ? mExterior->skyLight() : vsg::vec4{};
                mBounce->finish(*profile, sun, data[1].xyz, sky, mOutside ? data[0].xyz : vsg::vec3{});
            }

            // The uniform contains the whole view. Only lights reaching a fragment consume
            // that fragment's budget, so unrelated fixtures cannot darken another room.
            using Grid = Render::LightGrid;
            const auto budget = clustered ? Grid::capacity : settings.mMaxLights.get();
            const auto lights = mVisibleLights.select(Grid::capacity, budget);
            mSelectedLights = lights;
            data[1].w = static_cast<float>(budget);
            data[2].w = static_cast<float>(lights.size());
            size_t offset = 5;
            for (const auto& light : lights)
            {
                const auto& p = light.mPosition;
                const auto& c = light.mColor;
                data[offset++] = vsg::vec4(p.x, p.y, p.z, light.mRadius);
                data[offset++] = vsg::vec4(c.r, c.g, c.b, light.mSpot ? 1.f + light.mSpot->mFalloff : 0.f);
            }
            data[lightGridOffset] = vsg::vec4{};
            if (clustered && !lights.empty())
            {
                const float x = static_cast<float>(projection[0][0]), y = static_cast<float>(projection[1][1]);
                Grid grid;
                grid.build(lights, x, y);
                if (!mReportedClusters && lights.size() > 1)
                {
                    mReportedClusters = true;
                    Log(Debug::Verbose) << "VSG clustered lighting: " << lights.size() << " lights in "
                                        << grid.mCells.size() << " cells";
                }
                data[lightGridOffset] = vsg::vec4(x, y, Grid::width, Grid::height);
                std::memcpy(&data[lightGridOffset + 1], grid.mCells.data(), sizeof(grid.mCells));
            }
            mLights->dirty();
            return sun;
        }
    };

    VsgScene::VsgScene(const VsgOptions& options, VkExtent2D extent, VkFormat format)
        : mImpl(std::make_unique<Impl>(options, extent, format))
    {
    }

    VsgScene::VsgScene(Resource::ResourceSystem& resources, const EsmLoader::CellContent& cell,
        const EsmLoader::Interior& interior, std::string_view suffix, VkExtent2D extent, VkFormat format, bool indirect,
        bool paged, PFN_vkCmdDrawIndexedIndirectCountKHR drawCount, VkPhysicalDevice device)
        : mImpl(std::make_unique<Impl>())
    {
        VkFormatProperties properties{};
        vkGetPhysicalDeviceFormatProperties(device, VsgEffects::hdrFormat, &properties);
        constexpr auto required = VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT | VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT
            | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
        mImpl->mSupportsHdr = (properties.optimalTilingFeatures & required) == required;
        mImpl->mIndirect = indirect;
        mImpl->mPaged = indirect && paged;
        mImpl->mDrawCount = drawCount;
        mImpl->mImages = resources.getImageManager();
        mImpl->mVfs = resources.getVFS();
        mImpl->init(*resources.getVFS(), *resources.getNifFileManager(), cell.mCellName, cell.mPlacements, interior,
            suffix, extent, format);
    }

    // The shared graph belongs exclusively to the recording packet until its
    // CPU traversal completes. The GPU lifetime is handled separately by slots.
    void VsgScene::beforeWrite()
    {
        if (mRecording.valid())
        {
            mRecording.wait();
            mRecording = {};
        }
    }

    VsgScene::~VsgScene()
    {
        beforeWrite();
    }

    bool VsgScene::hasModel(std::uint32_t id) const
    {
        return mImpl->mModels->hasModel(id);
    }

    void VsgScene::update(std::uint32_t id, bool enabled, const Physics::Transform& pose, float scale)
    {
        beforeWrite();
        mImpl->mModels->update(id, enabled, pose, scale);
        if (const auto it = mImpl->mLightIndices.find(id); it != mImpl->mLightIndices.end())
        {
            auto& state = mImpl->mPlacedLights[it->second];
            state.mEnabled = enabled;
            const auto& q = pose.mRotation;
            state.mRotation = glm::dquat(q[3], q[0], q[1], q[2]);
            mImpl->mRoom.mLights[it->second].mScale = scale;
            auto& p = mImpl->mRoom.mLights[it->second].mPosition.pos;
            p[0] = pose.mPosition.mX;
            p[1] = pose.mPosition.mY;
            p[2] = pose.mPosition.mZ;
        }
    }

    void VsgScene::updateParts(std::uint32_t id, std::span<const Physics::RigidState> parts)
    {
        beforeWrite();
        mImpl->mModels->updateParts(id, parts);
    }

    void VsgScene::setCamera(const Render::CameraView& view, const Render::Perspective& projection)
    {
        beforeWrite();
        mImpl->setProjection(projection);
        mImpl->updateView(view);
    }

    void VsgScene::setEffects(std::shared_ptr<Render::SceneSource> effects)
    {
        beforeWrite();
        auto& impl = *mImpl;
        if (!impl.mTransient && !effects)
            return;
        if (!impl.mTransient)
        {
            impl.mTransient = std::make_unique<VsgActors>(impl.mLights);
            impl.mTransientRoot->addChild(impl.mTransient->root());
        }
        impl.mEffectSource = std::move(effects);
    }

    void VsgScene::setActors(std::shared_ptr<Render::SceneSource> actors)
    {
        beforeWrite();
        if (!actors)
            throw std::invalid_argument("Missing actor scene source");
        if (!mImpl->mActors)
        {
            mImpl->mActors = std::make_unique<VsgActors>(mImpl->mLights, mImpl->mImages);
            if (mImpl->mIndirect && !std::getenv("NUMIDIUM_CPU_MORPHS"))
            {
                mImpl->mActors->enableMorphCompute();
                mImpl->mCompute->addChild(mImpl->mActors->compute());
            }
            mImpl->mRoot->addChild(mImpl->mActors->root());
        }
        mImpl->mActorSource = std::move(actors);
    }

    void VsgScene::updateGrid(Resource::ResourceSystem& resources, const EsmLoader::CellContent& cell,
        const EsmLoader::Interior& lighting, std::string_view)
    {
        beforeWrite();
        // Keep the page cache, actor instances and camera when the active grid moves.
        auto& impl = *mImpl;
        if (impl.mBounce && !impl.mOutside)
            impl.mBounce->invalidate();
        impl.mModels->populate(*resources.getNifFileManager(), cell.mPlacements);
        impl.setLighting(lighting);
        impl.mGridChanged = true;
    }

    bool VsgScene::exterior() const
    {
        return mImpl->mExterior && mImpl->mExterior->hasTerrain();
    }

    void VsgScene::setExterior(unsigned mask, const ExteriorFrame& frame, const EsmLoader::Interior& lighting)
    {
        beforeWrite();
        auto& impl = *mImpl;
        auto& geometry = impl.mGeometry;
        geometry.mLines.clear();
        geometry.mTriangles.clear();
        if (frame.mDebugOverlay)
            for (const auto& batch : *frame.mDebugOverlay)
            {
                geometry.mLines.insert(geometry.mLines.end(), batch->mLines.begin(), batch->mLines.end());
                geometry.mTriangles.insert(
                    geometry.mTriangles.end(), batch->mTriangles.begin(), batch->mTriangles.end());
            }
        // Interior water can also allocate the exterior rendering passes.
        impl.mOutside = frame.mTerrain != nullptr;
        impl.mRoom.mAmbient = lighting.mAmbient;
        impl.mRoom.mDirectional = lighting.mDirectional;
        impl.mRoom.mDirectionalFade = lighting.mDirectionalFade;
        impl.mRoom.mAzimuth = lighting.mAzimuth;
        impl.mRoom.mElevation = lighting.mElevation;
        auto& data = *impl.mLights;
        data[0] = color(lighting.mAmbient);
        data[1] = color(lighting.mDirectional);
        data[3] = color(lighting.mFog);
        data[4].x = lighting.mFogNear;
        data[4].y = lighting.mFogFar;
        // The instanced groundcover vertex path uses the otherwise unused alpha and range components.
        data[0].w = frame.mWind;
        auto& vegetation = data[lightingVectors - 1];
        const auto& wind = frame.mCloudRotation;
        vegetation.y = std::lerp(wind[0], wind[2], frame.mCloudBlend);
        vegetation.z = std::lerp(wind[1], wind[3], frame.mCloudBlend);
        data[4].w = static_cast<float>(frame.mTime);
        if (!impl.mExterior && !frame.mTerrain && !frame.mSkyEnabled && !frame.mVisibleWater)
            return;
        if (!impl.mExterior)
        {
            impl.mExterior = std::make_unique<VsgExterior>(*impl.mVfs, impl.mLights, impl.mImages);
            if (impl.mPaged)
            {
                impl.mPageCompute = impl.mExterior->enablePaging(impl.mCamera, impl.mDrawCount);
                impl.mCompute->addChild(impl.mPageCompute);
            }
            impl.mRoot->addChild(impl.mExterior->root());
        }
        if (frame.mWeather && !impl.mWeather)
        {
            impl.mWeather = std::make_unique<VsgActors>(impl.mLights);
            impl.mSkyTransform = vsg::MatrixTransform::create();
            impl.mSkyTransform->addChild(impl.mWeather->root());
            impl.mRoot->addChild(impl.mSkyTransform);
        }
        if (impl.mWeather)
        {
            impl.mStars = frame.mStars;
            impl.mStarOpacity = frame.mStarOpacity;
            impl.mWeatherSource = frame.mWeather;
        }
        impl.mPageAnchor.reset();
        if (frame.mPageAnchor)
            impl.mPageAnchor = vector(*frame.mPageAnchor);
        impl.mExterior->setFrame(mask, frame);
    }

    vsg::ref_ptr<vsg::Group> VsgScene::mapRoot() const
    {
        auto group = vsg::Group::create();
        group->addChild(mImpl->mModels->root());
        if (mImpl->mExterior)
        {
            group->addChild(mImpl->mExterior->terrain());
            group->addChild(mImpl->mExterior->objects());
        }
        return group;
    }

    bool VsgScene::prepareEffects(VkExtent2D extent, bool drawMap, unsigned slot,
        const Render::LightingProfile& profile, const EffectChain& effects, double time, Misc::Performance* stats)
    {
        auto& impl = *mImpl;
        impl.mProjection->aspectRatio = double(extent.width) / extent.height;
        auto lighting = impl.mSupportsHdr ? profile.resolved() : Render::LightingProfile{};
        lighting.mMonochromeTint = profile.mMonochromeTint;
        const double scale = Settings::video().mRenderScale;
        if (lighting.mTemporalAA > 0)
        {
            // Centred eight-sample Halton sequence in pixel units. Use the
            // actual render extent, including odd-sized scaled windows.
            const auto sample = impl.mSample++ % 8;
            constexpr double y[] = { -1, 2, -3, 0, 3, -2, 1, 4 };
            constexpr double x[] = { 0, -4, 4, -6, 2, -2, 6, -7 };
            impl.mProjection->mJitter = { (x[sample] + .875) / (8 * std::max(1., std::round(scale * extent.width))),
                (y[sample] - .5) / (4.5 * std::max(1., std::round(scale * extent.height))), 0. };
        }
        else
        {
            const double offset = Settings::video().mTemporalAntialiasing ? ((impl.mSample++ & 1) ? 0.5 : -0.5) : 0.;
            impl.mProjection->mJitter = { offset / (scale * extent.width), -offset / (scale * extent.height), 0. };
        }
        // Sky draws also run outside litView, so send the target encoding with the fog.
        (*impl.mLights)[3].w = float(lighting.mExposure > 0);
        (*impl.mLights)[lightingVectors - 1].x
            = impl.mExterior && impl.mExterior->hasTerrain() ? lighting.mWindResponse : 0.f;
        const int quality = impl.mIndirect && lighting.mWorldBounce > 0 ? lighting.mBounceQuality : 0;
        const bool fieldChanged = quality != (impl.mBounce ? impl.mBounce->quality() : 0);
        if (fieldChanged)
        {
            if (impl.mBounce)
            {
                std::erase(impl.mCompute->children, vsg::ref_ptr<vsg::Node>(impl.mBounce->commands()));
                impl.mEffects.mBounceField = {};
                impl.mBounce.reset();
            }
            if (quality)
            {
                impl.mBounce = std::make_unique<VsgBounce>(quality);
                impl.mCompute->addChild(impl.mBounce->commands());
                impl.mEffects.mBounceField = impl.mBounce->field();
            }
        }
        if (impl.mBounce)
        {
            impl.mBounce->begin(impl.mLook->eye, lighting, impl.mOutside);
            impl.mModels->gather(*impl.mBounce);
            if (impl.mActors)
                impl.mActors->gather(*impl.mBounce);
            if (impl.mTransient)
                impl.mTransient->gather(*impl.mBounce);
            if (impl.mOutside && impl.mExterior)
                impl.mExterior->gather(*impl.mBounce);
        }
        // Preserve the world direction. Round-tripping the float view-space light through
        // the camera would invalidate stationary shadows on small camera rotations.
        if (impl.mExterior)
            impl.mExterior->setLighting(lighting);
        const auto sun = impl.updateLights(&lighting);
        const bool changed = impl.mEffects.prepare(extent, *impl.mCamera, sun, impl.mExterior.get(), lighting,
            impl.mActors != nullptr, effects, time, impl.mProjection->mJitter, impl.mSelectedLights, impl.mSpotShadows);
        auto auxiliary = impl.mEffects.auxiliary();
        auxiliary.mMap = drawMap;
        auxiliary.mStats = stats;
        impl.mModels->prepare(auxiliary, slot);
        if (stats)
            impl.mEffects.report(*stats);
        if (impl.mExterior)
            impl.mExterior->prepare(auxiliary, slot);
        if (impl.mActors)
        {
            auto& projection = *impl.mHandsProjection;
            projection.fieldOfViewY = Settings::camera().mFirstPersonFieldOfView;
            projection.nearDistance = impl.mProjection->nearDistance;
            projection.farDistance = impl.mProjection->farDistance;
            projection.aspectRatio = impl.mProjection->aspectRatio;
            projection.mOffset = impl.mProjection->mOffset;
        }
        return changed || fieldChanged;
    }

    void VsgScene::attach(const SceneGraphs& graphs, vsg::RenderGraph& output)
    {
        auto& impl = *mImpl;
        impl.mEffects.attach(graphs, output, impl.mCamera, impl.mRoot, impl.mModels->root(), impl.mActors.get(),
            impl.mTransientRoot, impl.mExterior.get(), impl.mLights);
        if (impl.mActors)
        {
            // The view model uses its own FOV and fresh reverse depth. Never
            // include it in the shadow, map, reflection or temporal history.
            const auto extent = graphs.mMain.window->extent2D();
            // RenderGraph clears the dedicated window depth once. Keep this view
            // registered across POV changes so its compile context stays valid.
            output.clearValues.back().depthStencil = { 0, 0 };
            auto camera = vsg::Camera::create(
                impl.mHandsProjection, impl.mLook, vsg::ViewportState::create(0, 0, extent.width, extent.height));
            output.addChild(sceneView(camera, unshadowedView(impl.mActors->firstPerson())));
            Log(Debug::Verbose) << "VSG first person view: " << impl.mHandsProjection->fieldOfViewY;
        }
    }

    std::vector<VsgScene::Change> VsgScene::updateScene(Render::FrameTime time)
    {
        if (time.mAdvance)
            mImpl->mSimulationTime = time.mSimulation;
        mImpl->mModels->animate(static_cast<float>(mImpl->mSimulationTime));
        mImpl->mEffectLights.clear();
        const auto collectLights = [&](const Render::Hierarchy& scene) {
            scene.traverse([&](size_t, Render::ScenePath path, const glm::dmat4& world) {
                const auto& light = path.back()->mLight;
                if (!light || light->mRadius <= 0)
                    return;
                const auto& p = world[3];
                const auto& c = light->mColor;
                mImpl->mEffectLights.emplace_back(
                    vsg::dvec4(p.x, p.y, p.z, light->mRadius), vsg::vec4(c.r, c.g, c.b, 1));
            });
        };
        bool actors = false;
        if (mImpl->mActors)
        {
            const auto& scene = mImpl->mActorSource->sample(time);
            actors = mImpl->mActors->update(scene);
            collectLights(scene);
        }
        if (mImpl->mExterior)
            mImpl->mExterior->selectPages(mImpl->mPageAnchor.value_or(mImpl->mLook->eye), time.mReference);
        const auto pages = mImpl->mExterior ? mImpl->mExterior->update(time.mFrame) : VsgExterior::Changes{};
        const bool grid = std::exchange(mImpl->mGridChanged, false);
        if (mImpl->mSkyTransform)
            mImpl->mSkyTransform->matrix = vsg::translate(mImpl->mLook->eye);
        static const Render::Hierarchy empty;
        bool weather = false;
        if (mImpl->mWeather)
        {
            const auto& scene = mImpl->mWeatherSource ? mImpl->mWeatherSource->sample(time) : empty;
            const auto stars = mImpl->mStars && !scene.mRoots.empty() ? scene.mNodes[scene.mRoots.front()].mId : 0;
            weather = mImpl->mWeather->update(scene, VsgActors::Mode::World, stars, mImpl->mStarOpacity);
        }
        bool effects = false;
        if (mImpl->mTransient)
        {
            const auto& scene = mImpl->mEffectSource ? mImpl->mEffectSource->sample(time) : empty;
            collectLights(scene);
            effects = mImpl->mTransient->update(scene);
        }
        if (effects)
            Log(Debug::Verbose) << "VSG effect roots: " << mImpl->mTransient->root()->children.size();
        std::vector<Change> changes;
        const auto add = [&](vsg::ref_ptr<vsg::Group> branch, vsg::ref_ptr<vsg::Group> compute = {}) {
            if (branch)
                changes.push_back({ branch, compute });
        };
        if (actors)
        {
            // The main view groups all actors. Auxiliary views reference the categories directly.
            add(mImpl->mActors->root(), mImpl->mActors->compute());
            add(mImpl->mActors->characters());
            add(mImpl->mActors->objects());
        }
        if (mImpl->mActors && mImpl->mActors->playerChanged())
        {
            add(mImpl->mActors->player());
            add(mImpl->mActors->firstPerson());
        }
        if (grid)
            add(mImpl->mModels->root(), mImpl->mModels->compute());
        if (pages.mScenery)
        {
            add(mImpl->mExterior->objects(), mImpl->mPageCompute);
            add(mImpl->mExterior->casters());
            add(mImpl->mExterior->staticCasters());
        }
        if (pages.mTerrain || pages.mScenery)
            mImpl->mEffects.invalidateShadows();
        if (pages.mTerrain)
            add(mImpl->mExterior->terrain());
        if (pages.mSky)
            add(mImpl->mExterior->sky());
        if (weather)
            add(mImpl->mWeather->root());
        if (effects)
            add(mImpl->mTransient->root());
        return changes;
    }

    const Render::DebugGeometry& VsgScene::debugGeometry() const
    {
        return mImpl->mGeometry;
    }

    void VsgScene::drawCollision(const Physics::Scene& scene)
    {
        beforeWrite();
        if (!mImpl->mDebug)
            return;
        auto& lines = mImpl->mGeometry.mLines;
        lines.clear();
        scene.debugQueries().debugTriangles([&](Physics::Point a, Physics::Point b, Physics::Point c) {
            for (const auto& p : { a, b, b, c, c, a })
                lines.push_back({ { p.mX, p.mY, p.mZ } });
        });
    }

    vsg::ref_ptr<vsg::Group> VsgScene::compute() const
    {
        return mImpl->mCompute;
    }

    vsg::ref_ptr<vsg::Group> VsgScene::root() const
    {
        return mImpl->mRoot;
    }

    vsg::ref_ptr<vsg::Camera> VsgScene::camera() const
    {
        return mImpl->mCamera;
    }

    void VsgScene::update(double seconds)
    {
        beforeWrite();
        // Inspection controls only. VSG handles the camera viewport and aspect on resize.
        const auto* keys = SDL_GetKeyboardState(nullptr);
        const int yaw = keys[SDL_SCANCODE_RIGHT] - keys[SDL_SCANCODE_LEFT];
        const int pitch = keys[SDL_SCANCODE_DOWN] - keys[SDL_SCANCODE_UP];
        const int forward = keys[SDL_SCANCODE_W] - keys[SDL_SCANCODE_S];
        const int right = keys[SDL_SCANCODE_D] - keys[SDL_SCANCODE_A];
        const int up = keys[SDL_SCANCODE_E] - keys[SDL_SCANCODE_Q];
        if (!yaw && !pitch && !forward && !right && !up)
            return;
        auto& camera = mImpl->mPreview;
        camera.mYaw += yaw * seconds * 1.6;
        camera.mPitch = std::clamp(camera.mPitch + pitch * seconds * 1.6, -1.56, 1.56);
        const auto view = camera.view();
        camera.mEye += (vector(view.mForward) * static_cast<double>(forward)
                           + vsg::dvec3(std::cos(camera.mYaw) * right, -std::sin(camera.mYaw) * right, up))
            * (seconds * 220.0);
        mImpl->updateView(camera.view());
    }
}
