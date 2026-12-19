#include "loadingscreen.hpp"

#include <algorithm>
#include <atomic>
#include <limits>

#include <osgViewer/Viewer>

#include <osg/Texture2D>

#include <MyGUI_LanguageManager.h>

#include <components/debug/debuglog.hpp>
#include <components/myguiplatform/myguirendermanager.hpp>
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

    LoadingScreen::LoadingScreen(Resource::ResourceSystem* resourceSystem, osgViewer::Viewer* viewer)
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
        addFrameCopyCallbacks();
    }

    LoadingScreen::~LoadingScreen()
    {
        auto* camera = MyGUIPlatform::RenderManager::getInstance().getCamera();
        camera->removePreDrawCallback(mCopyBeforeGui);
        camera->removePostDrawCallback(mCopyAfterGui);
    }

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

    // The draw thread may still be drawing an older frame when a copy is requested, so the request is a frame number
    class CopyFramebufferToTextureCallback : public osg::Camera::DrawCallback
    {
    public:
        CopyFramebufferToTextureCallback(osg::Texture2D* texture)
            : mTexture(texture)
        {
        }

        void operator()(osg::RenderInfo& renderInfo) const override
        {
            if (renderInfo.getState()->getFrameStamp()->getFrameNumber() != mFrame)
                return;

            const osg::Viewport* viewPort = renderInfo.getCurrentCamera()->getViewport();
            int w = static_cast<int>(viewPort->width());
            int h = static_cast<int>(viewPort->height());
            mTexture->copyTexImage2D(*renderInfo.getState(), 0, 0, w, h);
        }

        void request(unsigned int frame) { mFrame = frame; }

    private:
        std::atomic<unsigned int> mFrame = std::numeric_limits<unsigned int>::max();
        osg::ref_ptr<osg::Texture2D> mTexture;
    };

    void LoadingScreen::addFrameCopyCallbacks()
    {
        osg::ref_ptr<osg::Texture2D> texture = new osg::Texture2D;
        texture->setWrap(osg::Texture::WRAP_S, osg::Texture::CLAMP_TO_EDGE);
        texture->setWrap(osg::Texture::WRAP_T, osg::Texture::CLAMP_TO_EDGE);
        texture->setInternalFormat(GL_RGB);
        texture->setResizeNonPowerOfTwoHint(false);
        mGuiTexture = std::make_shared<MyGUIPlatform::OSGTexture>(texture);

        osg::Camera* guiCamera = MyGUIPlatform::RenderManager::getInstance().getCamera();
        mCopyBeforeGui = new CopyFramebufferToTextureCallback(texture);
        guiCamera->addPreDrawCallback(mCopyBeforeGui);
        mCopyAfterGui = new CopyFramebufferToTextureCallback(texture);
        guiCamera->addPostDrawCallback(mCopyAfterGui);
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

        if (const osgUtil::IncrementalCompileOperation* ico = mViewer->getIncrementalCompileOperation())
        {
            mOldIcoMin = ico->getMinimumTimeAvailableForGLCompileAndDeletePerFrame();
            mOldIcoMax = ico->getMaximumNumOfObjectsToCompilePerFrame();
        }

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

        if (osgUtil::IncrementalCompileOperation* ico = mViewer->getIncrementalCompileOperation())
        {
            ico->setMinimumTimeAvailableForGLCompileAndDeletePerFrame(mOldIcoMin);
            ico->setMaximumNumOfObjectsToCompilePerFrame(mOldIcoMax);
        }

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

    void LoadingScreen::requestFrameCopy()
    {
        // Copy the current framebuffer onto a texture and display that texture as the background image
        // Note, we could also set the camera to disable clearing and have the background image transparent,
        // but then we get shaking effects on buffer swaps.

        // The window may hold any of the previous frames, so a copy of the frame drawn right before this one is kept
        const unsigned int frame = mViewer->getFrameStamp()->getFrameNumber();
        if (mCopiedFrame != frame - 1)
            mCopyBeforeGui->request(frame);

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
        mCopyAfterGui->request(*mCopiedFrame);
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

        osg::Stats* const stats = mViewer->getViewerStats();
        const unsigned frameNumber = mViewer->getFrameStamp()->getFrameNumber();

        stats->setAttribute(frameNumber, "Loading", 1);

        mResourceSystem->reportStats(frameNumber, stats);
        if (osgUtil::IncrementalCompileOperation* ico = mViewer->getIncrementalCompileOperation())
        {
            ico->setMinimumTimeAvailableForGLCompileAndDeletePerFrame(1.f / getTargetFrameRate());
            ico->setMaximumNumOfObjectsToCompilePerFrame(1000);
        }

        // at the time this function is called we are in the middle of a frame,
        // so out of order calls are necessary to get a correct frameNumber for the next frame.
        // refer to the advance() and frame() order in Engine::go()
        mViewer->eventTraversal();
        mViewer->updateTraversal();
        mViewer->renderingTraversals();
        mViewer->advance(mViewer->getFrameStamp()->getSimulationTime());

        mLastRenderTime = mTimer.time_m();
    }

}
