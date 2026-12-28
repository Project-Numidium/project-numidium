#include "vsgscene.hpp"

#include "../mwluav2/presentation.hpp"
#include "vsgmodels.hpp"
#include "vsgwindow.hpp"

#include <components/debug/debuglog.hpp>
#include <components/esmloader/staticinterior.hpp>
#include <components/luav2/bundle.hpp>
#include <components/luav2/runtime.hpp>
#include <components/misc/pathhelpers.hpp>
#include <components/misc/strings/algorithm.hpp>
#include <components/resource/niffilemanager.hpp>
#include <components/settings/values.hpp>
#include <components/toutf8/toutf8.hpp>
#include <components/vfs/manager.hpp>
#include <components/vfs/registerarchives.hpp>

#include <SDL3/SDL.h>
#include <vsg/maths/transform.h>

#include <algorithm>
#include <numbers>
#include <sstream>

namespace MWRender
{
    namespace
    {
        constexpr size_t maxLights = 128;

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

                    loadText(lua, rules->mSource, rules->mPath);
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
        vsg::ref_ptr<vsg::Group> mRoot;
        vsg::ref_ptr<vsg::Camera> mCamera;
        vsg::ref_ptr<vsg::LookAt> mLook = vsg::LookAt::create();
        vsg::ref_ptr<vsg::vec4Array> mLights = vsg::vec4Array::create(static_cast<uint32_t>(5 + 2 * maxLights));
        Preview mPreview;
        EsmLoader::Interior mRoom;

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
            const auto& p = mPreview.mProjection;
            mCamera = vsg::Camera::create(vsg::Perspective::create(p.mVerticalFovDegrees, p.aspect(), p.mNear, p.mFar),
                mLook, vsg::ViewportState::create(0, 0, extent.width, extent.height));

            mRoom = std::move(scene.mLighting);
            std::erase_if(mRoom.mLights,
                [](const auto& source) { return source.mLight.mOffDefault || source.mLight.mRadius <= 0; });
            if (mRoom.mLights.size() > maxLights)
            {
                Log(Debug::Warning) << "VSG preview limited to " << maxLights << " active point lights";
                mRoom.mLights.resize(maxLights);
            }
            Log(Debug::Info) << "VSG interior: " << world.mCellName << ", " << mRoom.mLights.size() << " active lights";
            mLights->properties.dataVariance = vsg::DYNAMIC_DATA;
            auto& data = *mLights;
            data[0] = color(mRoom.mAmbient);
            data[1] = color(mRoom.mDirectional);
            data[3] = color(mRoom.mFog);
            const bool srgb = format == VK_FORMAT_B8G8R8A8_SRGB || format == VK_FORMAT_R8G8B8A8_SRGB;
            data[4] = vsg::vec4{ mRoom.mFogNear, mRoom.mFogFar > mRoom.mFogNear ? mRoom.mFogFar : 1e6f,
                srgb ? 1.f : 0.f, 0.f };
            updateView();

            Resource::NifFileManager meshes(&vfs, &encoder);
            mRoot = buildVsgModels(vfs, meshes, scene.mModels, mPreview.mNormalSuffix, mLights);
        }

        void updateView()
        {
            const auto view = mPreview.view();
            mLook->eye = vector(view.mEye);
            mLook->center = mLook->eye + vector(view.mForward);
            mLook->up = vector(view.mUp);

            const auto matrix = mLook->transform();
            const double a = vsg::radians(mRoom.mAzimuth), e = vsg::radians(mRoom.mElevation);
            auto& data = *mLights;
            data[2] = vsg::vec4(
                matrix * vsg::dvec4(std::sin(a) * std::cos(e), std::cos(a) * std::cos(e), std::sin(e), 0.0));
            data[2].w = static_cast<float>(mRoom.mLights.size());
            size_t i = 5;
            for (const auto& source : mRoom.mLights)
            {
                const auto& pos = source.mPosition.pos;
                data[i] = vsg::vec4(matrix * vsg::dvec4(pos[0], pos[1], pos[2], 1.0));
                data[i++].w = std::max(16.f, source.mLight.mRadius);
                data[i++] = color(source.mLight.mColor) * (source.mLight.mNegative ? -1.f : 1.f);
            }
            mLights->dirty();
        }
    };

    VsgScene::VsgScene(const VsgOptions& options, VkExtent2D extent, VkFormat format)
        : mImpl(std::make_unique<Impl>(options, extent, format))
    {
    }

    VsgScene::~VsgScene() = default;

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
        mImpl->updateView();
    }
}
