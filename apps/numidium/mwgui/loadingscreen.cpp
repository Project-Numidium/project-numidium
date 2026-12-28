#include "loadingscreen.hpp"
#include <components/sceneutil/frameloop.hpp>

#include <algorithm>
#include <atomic>
#include <limits>


#include <osg/Texture2D>

#include <MyGUI_LanguageManager.h>

#include "../mwrender/screenshotmanager.hpp"
#include <components/debug/debuglog.hpp>
#include <components/myguiplatform/myguitexture.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/settings/values.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/inputmanager.hpp"
#include "../mwbase/statemanager.hpp"
#include "../mwbase/windowmanager.hpp"

#include "../mwluav2/classes/services/loadingservice.hpp"
#include "../mwluav2/enums/enums.hpp"

namespace MWGui
{

    LoadingScreen::LoadingScreen(Resource::ResourceSystem* resourceSystem, SceneUtil::FrameLoop* viewer)
        : mResourceSystem(resourceSystem)
        , mViewer(viewer)
        , mTargetFrameRate(120.0)
        , mLastRenderTime(0.0)
        , mLoadingOnTime(0.0)
        , mImportantLabel(false)
        , mNestedLoadingCount(0)
        , mProgress(0)
        , mShowWallpaper(true)
    {
    }

    LoadingScreen::~LoadingScreen() = default;

    void LoadingScreen::setLabel(const std::string& label, bool important)
    {
        using Stage = LuaV2::LoadingStage;
        static constexpr std::pair<std::string_view, Stage> stages[] = {
            { "#{NumidiumEngine:LoadingContent}", Stage::Content },
            { "#{NumidiumEngine:LoadingRecords}", Stage::Records },
            { "#{NumidiumEngine:LoadingCells}", Stage::Cells },
            { "#{NumidiumEngine:LoadingCollision}", Stage::Collision },
            { "#{NumidiumEngine:LoadingTerrain}", Stage::Terrain },
            { "#{NumidiumEngine:LoadingWorld}", Stage::World },
            { "#{NumidiumEngine:InitializingData}", Stage::World },
            { "#{NumidiumEngine:LoadingPlayer}", Stage::Player },
            { "#{NumidiumEngine:LoadingScene}", Stage::Scene },
            { "#{NumidiumEngine:LoadingInterior}", Stage::Scene },
            { "#{NumidiumEngine:LoadingExterior}", Stage::Scene },
            { "#{NumidiumEngine:WorldReady}", Stage::Ready },
            { "#{NumidiumEngine:SavingInProgress}", Stage::Save },
            { "#{NumidiumEngine:LoadingInProgress}", Stage::Load },
        };
        mWorldFile.clear();
        mStage = Stage::Other;
        for (const auto& [key, stage] : stages)
            if (label == key)
                mStage = stage;
        mImportantLabel = important;
        mLabel = MyGUI::LanguageManager::getInstance().replaceTags(label).asUTF8();
    }

    void LoadingScreen::setContentFile(const std::string& file)
    {
        // GMST overrides may still change while loading. Display the raw filename.
        mStage = LuaV2::LoadingStage::Records;
        mWorldFile = file;
        mImportantLabel = false;
        mLabel.clear();
    }

    double LoadingScreen::getTargetFrameRate() const
    {
        double frameRateLimit = MWBase::Environment::get().getFrameRateLimit();
        if (frameRateLimit > 0)
            return std::min(frameRateLimit, mTargetFrameRate);
        else
            return mTargetFrameRate;
    }

    class DontComputeBoundCallback : public osg::Node::ComputeBoundingSphereCallback
    {
    public:
        osg::BoundingSphere computeBound(const osg::Node&) const override { return osg::BoundingSphere(); }
    };

    void LoadingScreen::loadingOn()
    {
        // Early-out if already on
        if (mNestedLoadingCount++ > 0)
            return;

        mLoadingOnTime = mTimer.time_m();

        // Assign dummy bounding sphere callback to avoid the bounding sphere of the entire scene being recomputed after
        // each frame of loading We are already using node masks to avoid the scene from being updated/rendered, but
        // node masks don't work for computeBound()
        mViewer->getSceneData()->setComputeBoundingSphereCallback(new DontComputeBoundCallback);


        mShowWallpaper = MWBase::Environment::get().getStateManager()->getState() == MWBase::StateManager::State_NoGame;
        MWBase::Environment::get().getWindowManager()->pushGuiMode(mShowWallpaper ? GM_LoadingWallpaper : GM_Loading);
    }

    void LoadingScreen::loadingOff()
    {
        if (--mNestedLoadingCount > 0)
            return;

        if (mLastRenderTime < mLoadingOnTime)
        {
            // the loading was so fast that we didn't show loading screen at all
            // we may still want to show the label if the caller requested it
            if (mImportantLabel)
            {
                MWBase::Environment::get().getWindowManager()->messageBox(mLabel);
                mImportantLabel = false;
            }
        }
        else
            mImportantLabel = false; // label was already shown on loading screen

        mViewer->getSceneData()->setComputeBoundingSphereCallback(nullptr);
        mViewer->getSceneData()->dirtyBound();

        if (mLoadingService)
        {
            try
            {
                mLoadingService->finish();
            }
            catch (const std::exception& error)
            {
                handleViewError(error);
            }
        }
        mLabel.clear();
        mStage = LuaV2::LoadingStage::Idle;
        mWorldLabel.clear();
        mWorldFile.clear();
        mWorldProgress = 0;
        mDisplayedProgress = 0;


        MWBase::Environment::get().getWindowManager()->removeGuiMode(GM_Loading);
        MWBase::Environment::get().getWindowManager()->removeGuiMode(GM_LoadingWallpaper);
    }

    void LoadingScreen::setProgressRange(size_t range)
    {
        mRange = range;
        mProgress = 0;
    }

    void LoadingScreen::setProgress(size_t value)
    {
        mProgress = std::min(value, mRange);
        draw();
    }

    void LoadingScreen::increaseProgress(size_t increase)
    {
        setProgress(mProgress + std::min(increase, mRange - mProgress));
    }

    bool LoadingScreen::needToDrawLoadingScreen()
    {
        if (mNestedLoadingCount == 0 || mTimer.time_m() <= mLastRenderTime + (1.0 / getTargetFrameRate()) * 1000.0)
            return false;

        // the minimal delay before a loading screen shows
        constexpr float initialDelay = 0.05f;

        bool alreadyShown = (mLastRenderTime >= mLoadingOnTime);
        double diff = (mTimer.time_m() - mLoadingOnTime);

        if (!alreadyShown)
        {
            // bump the delay by the current progress - i.e. if during the initial delay the loading
            // has almost finished, no point showing the loading screen now
            diff -= mProgress / static_cast<double>(std::max<size_t>(1, mRange)) * 100.f;
        }

        if (!mShowWallpaper && diff < initialDelay * 1000)
            return false;
        return true;
    }

    namespace
    {
        void updateBackdrop(osg::Texture2D* texture, const osg::Image& image)
        {
            osg::ref_ptr<osg::Image> copy = new osg::Image(image, osg::CopyOp::DEEP_COPY_ALL);
            copy->flipVertical();
            texture->setTextureSize(image.s(), image.t());
            texture->setImage(copy);
        }
    }

    osg::ref_ptr<osg::Texture2D> LoadingScreen::createBackdrop()
    {
        osg::ref_ptr<osg::Texture2D> texture = new osg::Texture2D;
        texture->setWrap(osg::Texture::WRAP_S, osg::Texture::CLAMP_TO_EDGE);
        texture->setWrap(osg::Texture::WRAP_T, osg::Texture::CLAMP_TO_EDGE);
        const auto* viewport = mViewer->getCamera()->getViewport();
        texture->setTextureSize(static_cast<int>(viewport->width()), static_cast<int>(viewport->height()));
        mGuiTexture = std::make_shared<MyGUIPlatform::OSGTexture>(texture);
        return texture;
    }

    void LoadingScreen::requestFrameCopy()
    {
        if (mCopiedFrame == mViewer->getFrameStamp()->getFrameNumber() - 1)
            return;
        auto* scene = dynamic_cast<MWRender::SceneCapture*>(mViewer->presenter());
        if (!scene || !mViewer->presenter()->ownsWorld())
        {
            mGuiTexture.reset();
            return;
        }
        auto texture = createBackdrop();
        if (!scene->captureScene([texture](const osg::Image& image) { updateBackdrop(texture, image); }))
            mGuiTexture.reset();
    }

    void LoadingScreen::handleViewError(const std::exception& error)
    {
        Log(Debug::Error) << "Luau loading screen: " << error.what();
        mLoadingService->endStartup();
        mLoadingService = nullptr;
    }

    void LoadingScreen::updateView(double elapsed)
    {
        if (!mLoadingService)
            return;
        try
        {
            const auto& windows = *MWBase::Environment::get().getWindowManager();
            const double local = mProgress / static_cast<double>(std::max<size_t>(1, mRange));
            // Nested terrain and scene loads each restart their own progress range.
            mDisplayedProgress = mWorldProgress > 0
                ? std::max(mDisplayedProgress, mWorldProgress + (1 - mWorldProgress) * local)
                : local;
            mLoadingService->draw({ mStage, mLabel, mWorldFile, mDisplayedProgress, windows.getMessagesCount() > 0,
                                      Settings::gui().mStretchMenuBackground },
                elapsed, mShowWallpaper ? nullptr : mGuiTexture);
        }
        catch (const std::exception& error)
        {
            handleViewError(error);
        }
    }

    void LoadingScreen::updateForFrame(const std::string& label, double fraction, const std::string& file)
    {
        if (label != mWorldLabel || file != mWorldFile)
        {
            mWorldLabel = label;
            setLabel(label, false);
            mWorldFile = file;
            setProgressRange(0);
            Log(Debug::Verbose) << "World loading " << fraction * 100 << "% " << mLabel << " " << file;
        }
        mWorldProgress = fraction;
        updateView((mTimer.time_m() - mLoadingOnTime) / 1000.0);
        mLastRenderTime = mTimer.time_m();
    }

    void LoadingScreen::copyNextFrame()
    {
        mCopiedFrame = mViewer->getFrameStamp()->getFrameNumber();
        auto texture = createBackdrop();
        mViewer->presenter()->capture([texture](const osg::Image& image) { updateBackdrop(texture, image); });
    }

    void LoadingScreen::draw()
    {
        if (!needToDrawLoadingScreen())
            return;

        if (!mShowWallpaper && mLastRenderTime < mLoadingOnTime)
            requestFrameCopy();

        const bool interactive = mLoadingService && mLoadingService->startupPending();
        MWBase::Environment::get().getInputManager()->update(0, true, !interactive);
        updateView((mTimer.time_m() - mLoadingOnTime) / 1000.0);

        Misc::FrameStats* const stats = mViewer->getViewerStats().get();
        const unsigned frameNumber = mViewer->getFrameStamp()->getFrameNumber();

        stats->setAttribute(frameNumber, "Loading", 1);

        mResourceSystem->reportStats(frameNumber, stats);

        // at the time this function is called we are in the middle of a frame,
        // so out of order calls are necessary to get a correct frameNumber for the next frame.
        // refer to the advance() and frame() order in Engine::go()
        mViewer->update();
        mViewer->present();
        mViewer->advance(mViewer->getFrameStamp()->getSimulationTime());

        mLastRenderTime = mTimer.time_m();
    }

}
