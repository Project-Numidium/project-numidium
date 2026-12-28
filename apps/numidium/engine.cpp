#include "engine.hpp"
#include <MyGUI_VertexData.h>
#include <components/sceneutil/frameloop.hpp>
#include <components/sceneutil/screencapture.hpp>

#include <components/myguiplatform/uipresenter.hpp>

#include "mwluav2/client.hpp"
#include "mwluav2/classes/services/loadingservice.hpp"
#include "mwgui/loadingscreen.hpp"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <fstream>
#include <future>
#include <system_error>

#include <osg/Stats>
#include <osg/Texture2D>
#include <osg/Timer>
#include <osgDB/ReaderWriter>
#include <osgDB/Registry>

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <components/sdlutil/display.hpp>

#include <glm/vec2.hpp>

#include <components/debug/debuglog.hpp>
#include <components/esm/gameformat.hpp>

#include <components/misc/framestats.hpp>
#include <components/misc/rng.hpp>

#include <components/vfs/manager.hpp>
#include <components/vfs/registerarchives.hpp>

#include <components/sdlutil/imagetosurface.hpp>
#include <components/sdlutil/sdlinputwrapper.hpp>
#include <components/sdlutil/sdlvideowrapper.hpp>

#include <components/resource/resourcesystem.hpp>
#include <components/resource/scenemanager.hpp>

#include <components/compiler/extensions0.hpp>


#include <components/sceneutil/workqueue.hpp>

#include <components/files/configurationmanager.hpp>

#include <components/version/version.hpp>

#include <components/l10n/manager.hpp>

#include <components/loadinglistener/asynclistener.hpp>
#include <components/loadinglistener/loadinglistener.hpp>

#include <components/misc/frameratelimiter.hpp>

#include <components/sceneutil/color.hpp>
#include <components/sceneutil/depth.hpp>
#include <components/sceneutil/unrefqueue.hpp>
#include <components/sceneutil/util.hpp>

#include <components/shader/shadermanager.hpp>

#include <components/settings/shadermanager.hpp>
#include <components/settings/values.hpp>

#include "mwinput/inputmanagerimp.hpp"

#include "mwgui/windowmanagerimp.hpp"

#include "mwlua/luamanagerimp.hpp"
#include "mwlua/worker.hpp"

#include "mwscript/interpretercontext.hpp"
#include "mwscript/scriptmanagerimp.hpp"

#include "mwsound/soundmanagerimp.hpp"

#include "mwworld/class.hpp"
#include "mwworld/datetimemanager.hpp"
#include "mwworld/worldimp.hpp"

#include "mwrender/vismask.hpp"

#include "mwclass/classes.hpp"

#include "mwdialogue/dialoguemanagerimp.hpp"
#include "mwdialogue/scripttest.hpp"

#include "mwmechanics/mechanicsmanagerimp.hpp"

#include "mwstate/statemanagerimp.hpp"

#include "profile.hpp"

namespace
{
    void checkSDLError(bool success)
    {
        if (!success)
            Log(Debug::Error) << "SDL error: " << SDL_GetError();
    }

    osg::ref_ptr<osg::Texture2D> readLogoTexture(const std::filesystem::path& path)
    {
        std::ifstream stream(path, std::ios_base::in | std::ios_base::binary);
        if (stream.fail())
        {
            Log(Debug::Error) << "Error: Failed to open " << path;
            return nullptr;
        }

        osgDB::ReaderWriter* reader = osgDB::Registry::instance()->getReaderWriterForExtension("png");
        if (reader == nullptr)
        {
            Log(Debug::Error) << "Error: Failed to read " << path << ", no png readerwriter found";
            return nullptr;
        }

        osgDB::ReaderWriter::ReadResult result = reader->readImage(stream);
        if (!result.success())
        {
            Log(Debug::Error) << "Error: Failed to read " << path << ": " << result.message() << " code "
                              << result.status();
            return nullptr;
        }

        osg::ref_ptr<osg::Texture2D> texture = new osg::Texture2D(result.getImage());
        texture->setFilter(osg::Texture::MIN_FILTER, osg::Texture::LINEAR_MIPMAP_LINEAR);
        texture->setFilter(osg::Texture::MAG_FILTER, osg::Texture::LINEAR);
        texture->setWrap(osg::Texture::WRAP_S, osg::Texture::CLAMP_TO_EDGE);
        texture->setWrap(osg::Texture::WRAP_T, osg::Texture::CLAMP_TO_EDGE);
        texture->setResizeNonPowerOfTwoHint(false);

        return texture;
    }

    // Shown instead of the logo when its files fail to load, so that the window is not left blank.
    osg::ref_ptr<osg::Texture2D> createSadFaceTexture()
    {
        // The rows go from the bottom up.
        constexpr unsigned char sadFace[]
            = { 0xff, 0x00, 0x00, 0xff, 0x00, 0xff, 0xff, 0x00, 0x00, 0x00, 0x00, 0x00, 0xff, 0x00, 0x00, 0xff };

        osg::ref_ptr<osg::Image> image = new osg::Image;
        image->allocateImage(4, 4, 1, GL_RED, GL_UNSIGNED_BYTE);
        std::copy(std::begin(sadFace), std::end(sadFace), image->data());

        osg::ref_ptr<osg::Texture2D> texture = new osg::Texture2D(image);
        texture->setFilter(osg::Texture::MIN_FILTER, osg::Texture::NEAREST);
        texture->setFilter(osg::Texture::MAG_FILTER, osg::Texture::NEAREST);
        texture->setWrap(osg::Texture::WRAP_S, osg::Texture::CLAMP_TO_EDGE);
        texture->setWrap(osg::Texture::WRAP_T, osg::Texture::CLAMP_TO_EDGE);

        return texture;
    }

    // The logo quads are centered in clip space, which spans from -1 to 1, so the logo takes a quarter of the shorter
    // side of the window. The shader keeps it square.
    constexpr float sLogoSize = 0.5f;

    // Center of the star in the texture coordinates of star.png.
    constexpr glm::vec2 sStarCenter(0.6122f, 0.4926f);
    constexpr double sStarTurnDuration = 2.4;
    constexpr std::chrono::milliseconds sFrameDuration{ 10 };

    class KeepAliveListener final : public Loading::Listener
    {
    public:
        void increaseProgress(std::size_t /*increase*/) override { mProgressed = true; }

        // Returns whether there was any progress since the last call.
        bool takeProgress() { return mProgressed.exchange(false); }

    private:
        std::atomic<bool> mProgressed{ false };
    };

    // The game data is not available while the VFS is being initialized, so the screen is limited to the logo
    // stored outside of the VFS.
    class StartupScreen
    {
    public:
        StartupScreen(SceneUtil::FrameLoop& viewer, SDL_Window* window, const std::filesystem::path& resDir)
            : mViewer(viewer)
            , mWindow(window)
        {
            osg::ref_ptr<osg::Texture2D> moon = readLogoTexture(resDir / "logo" / "moon.png");
            osg::ref_ptr<osg::Texture2D> star = readLogoTexture(resDir / "logo" / "star.png");
            mPresenter = viewer.presenter();
            if (moon && star)
            {
                mMoon = moon;
                mStar = star;
            }
            else
                mMoon = createSadFaceTexture();
        }

        // Keeps the window responding while the function is running in another thread and reporting its progress to the
        // given listener.
        template <class Function, class Initialize>
        void showWhile(Function&& function, Initialize&& initialize)
        {
            KeepAliveListener listener;
            std::future<void> future
                = std::async(std::launch::async, std::forward<Function>(function), std::ref(listener));
            draw();
            initialize();
            while (future.wait_for(sFrameDuration) != std::future_status::ready)
            {
                // The events are only pumped while the function makes progress, so that the OS still sees the window as
                // frozen if the function gets stuck.
                if (listener.takeProgress())
                    SDL_PumpEvents();

                draw();
            }

            future.get();
        }

    private:
        MyGUIPlatform::UiPresenter* mPresenter = nullptr;
        osg::ref_ptr<osg::Texture2D> mMoon, mStar;

        void drawLogo(osg::Texture2D* texture, float angle)
        {
            const glm::vec2 center = (sStarCenter - 0.5f) * sLogoSize;
            const float c = std::cos(angle);
            const float s = std::sin(angle);
            const auto vertex = [&](float u, float v) {
                const auto p = (glm::vec2(u, v) - 0.5f) * sLogoSize - center;
                const glm::vec2 q = center + glm::vec2(c * p.x - s * p.y, s * p.x + c * p.y);
                return MyGUI::Vertex{ q.x * std::min(1.f, float(mHeight) / mWidth),
                    q.y * std::min(1.f, float(mWidth) / mHeight), 0, 0xffffffff, u, v };
            };
            const MyGUI::Vertex quad[]
                = { vertex(0, 0), vertex(1, 0), vertex(1, 1), vertex(1, 1), vertex(0, 1), vertex(0, 0) };
            const MyGUIPlatform::Batch batch{ texture,
                std::make_shared<std::vector<MyGUI::Vertex>>(std::begin(quad), std::end(quad)), {}, std::size(quad) };
            mPresenter->draw({ &batch, 1 });
        }

        void setSize(int width, int height)
        {
            mWidth = width;
            mHeight = height;
        }

        void draw()
        {
            // The window events are left to be handled once the input is set up, so the viewport of the main camera
            // does not follow the window yet.
            int width = 0;
            int height = 0;
            SDL_GetWindowSizeInPixels(mWindow, &width, &height);
            if (width > 0 && height > 0 && (width != mWidth || height != mHeight))
                setSize(width, height);

            // Moves the frame time the shaders animate the logo by, but leaves the simulation time to Engine::go().
            mViewer.advance(mViewer.getFrameStamp()->getSimulationTime());
            if (mWidth <= 0 || mHeight <= 0)
                return;
            auto* stamp = mViewer.getFrameStamp();
            drawLogo(mMoon, 0);
            if (mStar)
                drawLogo(mStar, static_cast<float>(-2 * osg::PI * stamp->getReferenceTime() / sStarTurnDuration));
            mPresenter->present(stamp, true);
        }

        SceneUtil::FrameLoop& mViewer;
        SDL_Window* mWindow;
        int mWidth = 0;
        int mHeight = 0;
    };

    struct ScreenCaptureMessageBox
    {
        void operator()(std::string filePath) const
        {
            if (filePath.empty())
            {
                MWBase::Environment::get().getWindowManager()->scheduleMessageBox(
                    "#{NumidiumEngine:ScreenshotFailed}", MWGui::ShowInDialogueMode_Never);

                return;
            }

            auto l10n = MWBase::Environment::get().getL10nManager()->getContext("NumidiumEngine");
            std::string message = l10n->formatMessage("ScreenshotMade", { "file" }, { L10n::toUnicode(filePath) });

            MWBase::Environment::get().getWindowManager()->scheduleMessageBox(
                std::move(message), MWGui::ShowInDialogueMode_Never);
        }
    };

    struct IgnoreString
    {
        void operator()(std::string) const {}
    };

    class OsgFrameStats final : public Misc::FrameStats
    {
    public:
        explicit OsgFrameStats(osg::ref_ptr<osg::Stats> stats)
            : mStats(std::move(stats))
        {
        }

        bool collectStats(const std::string& category) const override { return mStats->collectStats(category); }

        void setAttribute(unsigned int frameNumber, const std::string& name, double value) override
        {
            mStats->setAttribute(frameNumber, name, value);
        }

    private:
        osg::ref_ptr<osg::Stats> mStats;
    };

    void reportStats(unsigned frameNumber, SceneUtil::FrameLoop& viewer, std::ostream& stream)
    {
        viewer.getViewerStats()->report(stream, frameNumber);
    }
}

bool NUMIDIUM::Engine::frame(unsigned frameNumber, float frametime)
{
    const osg::Timer* const timer = osg::Timer::instance();
    // Viewer stats times are relative to the viewer start tick, so express it on the clock the subsystems use
    const Misc::FrameClock::time_point statsEpoch = Misc::FrameClock::now()
        - std::chrono::duration_cast<Misc::FrameClock::duration>(
            std::chrono::duration<double>(timer->delta_s(mViewer->getStartTick(), timer->tick())));
    osg::Stats* const stats = mViewer->getViewerStats();
    Misc::FrameStats& frameStats = *mFrameStats;

    mEnvironment.setFrameDuration(frametime);

    try
    {
        // Stop the background GC started at the previous frame's end.
        // Input handling can run Lua (the menu key does), so the state
        // must not be collected from this point on.
        mLuaWorker->finishGc();
        mLuaManager->setWorldSessionActive(mClient->network().enteringWorld() || mStateManager->hasWorldSession());
        mClient->network().syncWorld(*mStateManager, *mClient);
        mInputManager->setWorldSessionActive(mStateManager->hasWorldSession());

        // update input
        {
            ScopedProfile<UserStatsType::Input> profile(statsEpoch, frameNumber, frameStats);
            mPresenter->beforeInput();
            mInputManager->update(frametime, false);
        }

        // When the window is minimized, pause the game. Currently this *has* to be here to work around a MyGUI bug.
        // If we are not currently rendering, then RenderItems will not be reused resulting in a memory leak upon
        // changing widget textures (fixed in MyGUI 3.3.2), and destroyed widgets will not be deleted (not fixed yet,
        // https://github.com/MyGUI/mygui/issues/21)
        {
            ScopedProfile<UserStatsType::Sound> profile(statsEpoch, frameNumber, frameStats);

            if (!mWindowManager->isWindowVisible())
            {
                mInputManager->takeActions();
                mSoundManager->pausePlayback();
                return false;
            }
            else
                mSoundManager->resumePlayback();

            // sound
            if (mUseSound)
                mSoundManager->update(frametime);
        }

        {
            ScopedProfile<UserStatsType::LuaSyncUpdate> profile(statsEpoch, frameNumber, frameStats);
            mClient->dispatchInput();
            const auto actions = mInputManager->takeActions();
            if (mStateManager->hasWorldSession())
            {
                LuaV2::ControlState state;
                mLuaManager->readControlPreferences(state);
                const bool alwaysRun = state.mAlwaysRun;
                mClient->network().updateInput(state, actions, *mClient);
                if (state.mAlwaysRun != alwaysRun)
                    mLuaManager->setAlwaysRun(state.mAlwaysRun);
            }
            else
                mLuaManager->synchronizedUpdate();
        }

        // update game state
        {
            ScopedProfile<UserStatsType::State> profile(statsEpoch, frameNumber, frameStats);
            const bool hadWorldSession = mStateManager->hasWorldSession();
            mStateManager->update();
            // Returning to the title unloads actor models during this update. Retire world callbacks
            // before PreRender can access the old scene for one more frame.
            if (hadWorldSession && !mStateManager->hasWorldSession())
                mClient->network().syncWorld(*mStateManager, *mClient);
        }

        // The SERVER advances gameplay and physics. Keep client animation and
        // visibility current even while the local simulation is paused.
        const bool paused = mWorld->getTimeManager()->isPaused();
        if (mStateManager->getState() != MWBase::StateManager::State_NoGame)
        {
            ScopedProfile<UserStatsType::Mechanics> profile(statsEpoch, frameNumber, frameStats);
            mMechanicsManager->updatePresentation(frametime);
        }

        // update world
        {
            ScopedProfile<UserStatsType::World> profile(statsEpoch, frameNumber, frameStats);

            if (mStateManager->getState() != MWBase::StateManager::State_NoGame)
            {
                mWorld->update(frametime, paused);
            }
        }

        // update GUI
        {
            ScopedProfile<UserStatsType::Gui> profile(statsEpoch, frameNumber, frameStats);
            mWindowManager->update(frametime);
        }
    }
    catch (const std::exception& e)
    {
        Log(Debug::Error) << "Error in frame: " << e.what();
    }

    const bool reportResource = stats->collectStats("resource");

    if (reportResource)
        stats->setAttribute(frameNumber, "UnrefQueue", static_cast<double>(mUnrefQueue->getSize()));

    mUnrefQueue->flush(*mWorkQueue);

    if (reportResource)
    {
        stats->setAttribute(frameNumber, "FrameNumber", frameNumber);

        mResourceSystem->reportStats(frameNumber, stats);

        stats->setAttribute(frameNumber, "WorkQueue", static_cast<double>(mWorkQueue->getNumItems()));
        stats->setAttribute(frameNumber, "WorkThread", static_cast<double>(mWorkQueue->getNumActiveThreads()));

        mMechanicsManager->reportStats(frameNumber, frameStats);
        mWorld->reportStats(frameNumber, frameStats);
        mLuaManager->reportStats(frameNumber, frameStats);

        stats->setAttribute(frameNumber, "StringRefId Count", static_cast<double>(ESM::StringRefId::totalCount()));
    }


    // Equipment updates can attach skinned meshes. The update traversal must bind them
    // to the player's skeleton before the first cull, even while the inventory pauses play.
    mClient->updateNetwork(frametime);
    mViewer->update();

    MWWorld::Ptr focus;
    {
        ScopedProfile<UserStatsType::Focus> profile(statsEpoch, frameNumber, frameStats);
        focus = mClient->updateFocusObject();
    }

    mClient->preRender(frametime, focus);

    // if there is a separate Lua thread, it starts the update now
    if (!mStateManager->hasWorldSession())
        mLuaWorker->allowUpdate(statsEpoch, frameNumber, frameStats);

    mViewer->present();

    if (!mStateManager->hasWorldSession())
        mLuaWorker->finishUpdate(statsEpoch, frameNumber, frameStats);

    // The Lua state is unused until the next frame starts: the worker collects
    // garbage through the frame tail and the framerate-limiter sleep.
    mLuaWorker->gc();

    return true;
}

NUMIDIUM::Engine::Engine(Files::ConfigurationManager& configurationManager)
    : mWindow(nullptr)
    , mEncoding(ToUTF8::WINDOWS_1252)
    , mScreenCaptureOperation(nullptr)
    , mSkipMenu(false)
    , mUseSound(true)
    , mCompileAll(false)
    , mCompileAllDialogue(false)
    , mWarningsMode(1)
    , mActivationDistanceOverride(-1)
    , mGrab(true)
    , mExportFonts(false)
    , mRandomSeed(0)
    , mNewGame(false)
    , mCfgMgr(configurationManager)
{
    Uint32 flags
        = SDL_INIT_VIDEO | SDL_INIT_GAMEPAD | SDL_INIT_JOYSTICK | SDL_INIT_SENSOR;
    if (SDL_WasInit(flags) == 0)
    {
        SDL_SetMainReady();
        if (!SDL_Init(flags))
        {
            throw std::runtime_error("Could not initialize SDL! " + std::string(SDL_GetError()));
        }
    }
}

NUMIDIUM::Engine::~Engine()
{
    if (mScreenCaptureOperation != nullptr)
    {
        mScreenCaptureOperation->stop();
        mScreenCaptureOperation = nullptr;
    }

    mLuaWorker = nullptr;
    mMechanicsManager = nullptr;
    mDialogueManager = nullptr;
    if (mStateManager)
    {
        mStateManager->setStateChangedCallback({});
        mStateManager->setDeathFinishedCallback({});
    }
    mClient = nullptr;
    mWindowManager = nullptr;
    mScriptManager = nullptr;
    mWorld = nullptr;
    mSoundManager = nullptr;
    mInputManager = nullptr;
    mStateManager = nullptr;
    mLuaManager = nullptr;
    mL10nManager = nullptr;

    mScriptContext = nullptr;

    mUnrefQueue = nullptr;
    mWorkQueue = nullptr;

    mPresenter = nullptr;
    mViewer = nullptr;

    mResourceSystem.reset();

    mEncoder = nullptr;

    if (mWindow)
    {
        SDL_DestroyWindow(mWindow);
        mWindow = nullptr;
    }

    SDL_Quit();

    Log(Debug::Info) << "Quitting peacefully.";
}

// Set data dir

void NUMIDIUM::Engine::setDataDirs(const Files::PathContainer& dataDirs)
{
    mDataDirs = dataDirs;
    mDataDirs.insert(mDataDirs.begin(), mResDir / "vfs");
    mFileCollections = Files::Collections(mDataDirs);
}

// Add BSA archive
void NUMIDIUM::Engine::addArchive(const std::string& archive)
{
    mArchives.push_back(archive);
}

// Set resource dir
void NUMIDIUM::Engine::setResourceDir(const std::filesystem::path& parResDir)
{
    mResDir = parResDir;
    if (!Version::checkResourcesVersion(mResDir))
        Log(Debug::Error) << "Resources dir " << mResDir
                          << " doesn't match Project Numidium binary, the game may work incorrectly.";
}

// Set start cell name
void NUMIDIUM::Engine::setCell(const std::string& cellName)
{
    mCellName = cellName;
}

void NUMIDIUM::Engine::addContentFile(const std::string& file)
{
    mContentFiles.push_back(file);
}

void NUMIDIUM::Engine::addGroundcoverFile(const std::string& file)
{
    mGroundcoverFiles.emplace_back(file);
}

void NUMIDIUM::Engine::setSkipMenu(bool skipMenu, bool newGame)
{
    mSkipMenu = skipMenu;
    mNewGame = newGame;
}

void NUMIDIUM::Engine::setUiPresenter(MyGUIPlatform::UiPresenter* presenter)
{
    mPresenter = presenter;
}

void NUMIDIUM::Engine::createWindow()
{
    const int screen = Settings::video().mScreen;
    const int width = Settings::video().mResolutionX;
    const int height = Settings::video().mResolutionY;
    const Settings::WindowMode windowMode = Settings::video().mWindowMode;
    const bool windowBorder = Settings::video().mWindowBorder;
    const auto display = SDLUtil::displayId(screen);
    SDL_WindowFlags flags
        = SDL_WINDOW_VULKAN | SDL_WINDOW_HIDDEN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;

    // Allows for Windows snapping features to properly work in borderless window
    SDL_SetHint("SDL_BORDERLESS_WINDOWED_STYLE", "1");
    SDL_SetHint("SDL_BORDERLESS_RESIZABLE_STYLE", "1");

    if (!windowBorder)
        flags |= SDL_WINDOW_BORDERLESS;

    SDL_SetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, Settings::video().mMinimizeOnFocusLoss ? "1" : "0");

    mWindow = SDL_CreateWindow("Project Numidium", width, height, flags);
    if (!mWindow)
        throw std::runtime_error(std::string("Creating the SDL Vulkan window failed: ") + SDL_GetError());
    const int center = SDL_WINDOWPOS_CENTERED_DISPLAY(display);
    SDL_SetWindowPosition(mWindow, center, center);
    if (windowMode == Settings::WindowMode::Fullscreen || windowMode == Settings::WindowMode::WindowedFullscreen)
        checkSDLError(SDLUtil::enterFullscreen(mWindow, width, height, windowMode == Settings::WindowMode::Fullscreen));
    else
        SDLUtil::restoreWindow(mWindow, width, height, true);
    SDL_ShowWindow(mWindow);
    SDL_SyncWindow(mWindow);

    setWindowIcon();

    int pixelWidth, pixelHeight;
    checkSDLError(SDL_GetWindowSizeInPixels(mWindow, &pixelWidth, &pixelHeight));
    mPresenter->initialize(mWindow);
    mViewer->resize(pixelWidth, pixelHeight);
}

void NUMIDIUM::Engine::setWindowIcon()
{
    std::ifstream windowIconStream;
    const auto windowIcon = mResDir / "numidium.png";
    windowIconStream.open(windowIcon, std::ios_base::in | std::ios_base::binary);
    if (windowIconStream.fail())
        Log(Debug::Error) << "Error: Failed to open " << windowIcon;
    osgDB::ReaderWriter* reader = osgDB::Registry::instance()->getReaderWriterForExtension("png");
    if (!reader)
    {
        Log(Debug::Error) << "Error: Failed to read window icon, no png readerwriter found";
        return;
    }
    osgDB::ReaderWriter::ReadResult result = reader->readImage(windowIconStream);
    if (!result.success())
        Log(Debug::Error) << "Error: Failed to read " << windowIcon << ": " << result.message() << " code "
                          << result.status();
    else
    {
        osg::ref_ptr<osg::Image> image = result.getImage();
        auto surface = SDLUtil::imageToSurface(image, true);
        SDL_SetWindowIcon(mWindow, surface.get());
    }
}

void NUMIDIUM::Engine::prepareEngine()
{
    osg::ref_ptr<osg::Group> rootNode(new osg::Group);
    mViewer->setSceneData(rootNode);

    createWindow();

    mVFS = std::make_unique<VFS::Manager>();

    StartupScreen(*mViewer, mWindow, mResDir).showWhile(
        [&](Loading::Listener& listener) {
            VFS::registerArchives(mVFS.get(), mFileCollections, mArchives, true, Settings::general().mIgnoredDataNames,
                &mEncoder.get()->getStatelessEncoder(), &listener);
        },
        [&] {
            // The VM and bundled sources are independent of archive indexing. Scripts
            // first access the VFS in Client::initialize, after MyGUI and input exist.
            mClient = std::make_unique<LuaV2::Client>(*mVFS, mResDir, mContentFiles);
        });

    mResourceSystem = std::make_unique<Resource::ResourceSystem>(
        mVFS.get(), Settings::cells().mCacheExpiryDelay, &mEncoder.get()->getStatelessEncoder());
    mResourceSystem->getSceneManager()->getShaderManager().setMaxTextureUnits(16);
    mResourceSystem->getSceneManager()->setUnRefImageDataAfterApply(
        false); // keep to Off for now to allow better state sharing
    mResourceSystem->getSceneManager()->setFilterSettings(Settings::general().mTextureMagFilter,
        Settings::general().mTextureMinFilter, Settings::general().mTextureMipmap,
        static_cast<float>(Settings::general().mAnisotropy));
    mEnvironment.setResourceSystem(*mResourceSystem);

    mWorkQueue = std::make_shared<SceneUtil::WorkQueue>(Settings::cells().mPreloadNumThreads);
    mUnrefQueue = std::make_unique<SceneUtil::UnrefQueue>();

    mScreenCaptureOperation = std::make_unique<SceneUtil::AsyncScreenCaptureOperation>(mWorkQueue,
        std::make_shared<SceneUtil::WriteScreenshotToFileOperation>(mCfgMgr.getScreenshotPath(),
            Settings::general().mScreenshotFormat,
            Settings::general().mNotifyOnSavedScreenshot ? std::function<void(std::string)>(ScreenCaptureMessageBox{})
                                                         : std::function<void(std::string)>(IgnoreString{})));

    mL10nManager = std::make_unique<L10n::Manager>(mVFS.get());
    mL10nManager->setPreferredLocales(Settings::general().mPreferredLocales, Settings::general().mGmstOverridesL10n);
    mEnvironment.setL10nManager(*mL10nManager);

    mStateManager = std::make_unique<MWState::StateManager>(
        [this](bool bypass) { mClient->network().newGame(mCellName, bypass); });
    mEnvironment.setStateManager(*mStateManager);

    mLuaManager = std::make_unique<MWLua::LuaManager>(mVFS.get(), mResDir / "lua_libs");
    mEnvironment.setLuaManager(*mLuaManager);
    mStateManager->setStateChangedCallback([this] {
        if (!mClient->network().usesReplicaScene())
            mWindowManager->updateVisible();
        mClient->ui().notifyStateChanged();
    });
    mStateManager->setDeathFinishedCallback([this] { mClient->ui().notifyPlayerDeathFinished(); });

    // Create input and UI first to set up a bootstrapping environment for
    // showing a loading screen and keeping the window responsive while doing so

    const auto keybinderUser = mCfgMgr.getUserConfigPath() / "input_v3.xml";
    bool keybinderUserExists = std::filesystem::exists(keybinderUser);
    if (!keybinderUserExists)
    {
        const auto input2 = (mCfgMgr.getUserConfigPath() / "input_v2.xml");
        if (std::filesystem::exists(input2))
        {
            keybinderUserExists = std::filesystem::copy_file(input2, keybinderUser);
            Log(Debug::Info) << "Loading keybindings file: " << keybinderUser;
        }
    }
    else
        Log(Debug::Info) << "Loading keybindings file: " << keybinderUser;

    const auto userdefault = mCfgMgr.getUserConfigPath() / "gamecontrollerdb.txt";
    const auto localdefault = mCfgMgr.getLocalPath() / "gamecontrollerdb.txt";

    std::filesystem::path userGameControllerdb;
    if (std::filesystem::exists(userdefault))
        userGameControllerdb = userdefault;

    std::filesystem::path gameControllerdb;
    if (std::filesystem::exists(localdefault))
        gameControllerdb = localdefault;
    else if (!mCfgMgr.getGlobalPath().empty())
    {
        const auto globaldefault = mCfgMgr.getGlobalPath() / "gamecontrollerdb.txt";
        if (std::filesystem::exists(globaldefault))
            gameControllerdb = globaldefault;
    }
    // else if it doesn't exist, pass in an empty path

    mWindowManager = std::make_unique<MWGui::WindowManager>(mWindow, mViewer, mResourceSystem.get(), mWorkQueue,
        mCfgMgr.getLogPath(), mResDir, mTranslationDataStorage, mEncoding, mExportFonts,
        Version::getNumidiumVersionDescription(), mCfgMgr, [viewer = mViewer.get()](bool render) {
            if (render)
            {
                viewer->update();
                viewer->present();
            }
            // at the time this function is called we are in the middle of a frame,
            // so out of order calls are necessary to get a correct frameNumber for the next frame.
            // refer to the advance() and frame() order in Engine::go()
            viewer->advance(viewer->getFrameStamp()->getSimulationTime());
        });
    mEnvironment.setWindowManager(*mWindowManager);

    auto takeScreenshot
        = [this] { mPresenter->capture([this](const osg::Image& frame) { (*mScreenCaptureOperation)(frame); }); };
    auto inputWrapper = std::make_unique<SDLUtil::InputWrapper>(mWindow, mGrab);
    inputWrapper->setResizeCallback([this](int width, int height) { mViewer->resize(width, height); });
    inputWrapper->setInputObserver([this](const SDL_Event& event) { mClient->ui().observeInput(event); });
    mInputManager = std::make_unique<MWInput::InputManager>(mWindow, std::move(inputWrapper), takeScreenshot,
        keybinderUser, keybinderUserExists, userGameControllerdb, gameControllerdb);
    mInputManager->setLookHandler([this](osg::Vec2f delta, osg::Vec2f gyro) {
        if (mClient->network().blocksLook())
            return osg::Vec2f();
        return mClient->camera().look(delta, gyro);
    });
    mClient->ui().initializeInput(mWindow);
    mEnvironment.setInputManager(*mInputManager);

    // Create sound system
    mSoundManager = std::make_unique<MWSound::SoundManager>(mVFS.get(), mUseSound);
    mEnvironment.setSoundManager(*mSoundManager);

    // The loading UI reads the content list while loadData runs on a worker thread.
    mWorld = std::make_unique<MWWorld::World>(
        mResourceSystem.get(), mActivationDistanceOverride, mCfgMgr.getUserDataPath(), mContentFiles);
    mEnvironment.setWorld(*mWorld);
    mEnvironment.setWorldModel(mWorld->getWorldModel());
    mEnvironment.setESMStore(mWorld->getStore());

    const MWWorld::Store<ESM::GameSetting>* gmst = &mWorld->getStore().get<ESM::GameSetting>();
    mL10nManager->setGmstLoader([gmst, misses = std::set<std::string, Misc::StringUtils::CiComp>()](
                                    std::string_view gmstName) mutable -> const std::string* {
        const ESM::GameSetting* res = gmst->search(gmstName);
        if (res && res->mValue.getType() == ESM::VT_String)
            return &res->mValue.getString();
        if (misses.emplace(gmstName).second)
            Log(Debug::Error) << "GMST " << gmstName << " not found";
        return nullptr;
    });

    mWindowManager->setStore(mWorld->getStore());

    // Load translation data
    mTranslationDataStorage.setEncoder(mEncoder.get());
    for (auto& mContentFile : mContentFiles)
        mTranslationDataStorage.loadTranslationData(mFileCollections, mContentFile);

    Compiler::registerExtensions(mExtensions);

    // Create script system
    mScriptContext = std::make_unique<MWScript::CompilerContext>(MWScript::CompilerContext::Type_Full);
    mScriptContext->setExtensions(&mExtensions);

    mScriptManager = std::make_unique<MWScript::ScriptManager>(mWorld->getStore(), *mScriptContext, mWarningsMode);
    mEnvironment.setScriptManager(*mScriptManager);

    // Create game mechanics system
    mMechanicsManager = std::make_unique<MWMechanics::MechanicsManager>();
    mEnvironment.setMechanicsManager(*mMechanicsManager);

    // Create dialog system
    mDialogueManager = std::make_unique<MWDialogue::DialogueManager>(mExtensions, mTranslationDataStorage);
    mEnvironment.setDialogueManager(*mDialogueManager);

    mLuaManager->loadPermanentStorage(mCfgMgr.getUserConfigPath());
    if (mSkipMenu)
        mClient->ui().mStartupScript = mStartupScript;
    mClient->initialize(mFileCollections, mCfgMgr.getUserDataPath(),
        static_cast<MWGui::LoadingScreen&>(*mWindowManager->getLoadingScreen()), mSkipMenu);
    mLuaManager->initPreLoad();

    Loading::Listener* listener = MWBase::Environment::get().getWindowManager()->getLoadingScreen();
    listener->setLabel("#{NumidiumEngine:LoadingContent}");
    Loading::AsyncListener asyncListener(*listener);
    auto dataLoading = std::async(std::launch::async,
        [&] { mWorld->loadData(mFileCollections, mGroundcoverFiles, mEncoder.get(), &asyncListener); });

    listener->loadingOn();
    listener->setProgressRange(1);
    // Content continues loading in parallel while the CLIENT presents its startup UI.
    while (mClient->loading().startupPending() && !mStateManager->hasQuitRequest())
    {
        listener->increaseProgress(0);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    mClient->loading().endStartup();

    const auto waitForLoading = [&] {
        using namespace std::chrono_literals;
        while (dataLoading.wait_for(50ms) != std::future_status::ready)
        {
            asyncListener.update();
            // Keep the window responsive while the loading reports no progress
            listener->increaseProgress(0);
        }
        dataLoading.get();
        asyncListener.update();
    };

    // The worker yields the store while the main thread runs the trusted CLIENT preparation.
    waitForLoading();
    mClient->prepareContent(*mWorld);
    // Replica scenes use the record store independently of the native player and gameplay windows.
    const auto& formats = mWorld->getGameFormats();
    const bool replicaScene = std::ranges::find(formats, ESM::GameFormat::TES4) != formats.end()
        && std::ranges::find(formats, ESM::GameFormat::TES3) == formats.end();
    dataLoading = std::async(std::launch::async, [&] {
        if (replicaScene)
            mWorld->getStore().setUp();
        else
            mWorld->finishLoading(&asyncListener);
    });
    waitForLoading();
    mSoundManager->warmStoreSounds();
    mClient->contentLoaded();
    listener->loadingOff();

    if (replicaScene)
    {
        mStateManager->useReplicaScene();
        mClient->network().useReplicaScene(*mViewer);
        mClient->engineReady();
        return;
    }

    mWorld->init(mMaxRecastLogLevel, mViewer, std::move(rootNode), mWorkQueue, *mUnrefQueue);
    mEnvironment.setWorldScene(mWorld->getWorldScene());
    mWorld->setupPlayer();
    mWorld->setRandomSeed(mRandomSeed);
    mWindowManager->initUI(mClient->ui());
    mLuaManager->initPostLoad();
    mClient->engineReady();

    // scripts
    if (mCompileAll)
    {
        std::pair<int, int> result = mScriptManager->compileAll();
        if (result.first)
            Log(Debug::Info) << "compiled " << result.second << " of " << result.first << " scripts ("
                             << 100 * static_cast<double>(result.second) / result.first << "%)";
    }
    if (mCompileAllDialogue)
    {
        std::pair<int, int> result = MWDialogue::ScriptTest::compileAll(&mExtensions, mWarningsMode);
        if (result.first)
            Log(Debug::Info) << "compiled " << result.second << " of " << result.first << " dialogue scripts ("
                             << 100 * static_cast<double>(result.second) / result.first << "%)";
    }

    // starts a separate lua thread if "lua num threads" > 0
    mFrameStats = std::make_unique<OsgFrameStats>(mViewer->getViewerStats());
    mLuaWorker = std::make_unique<MWLua::Worker>(*mLuaManager);
}

bool NUMIDIUM::Engine::applicationFrame(float dt)
{
    mEnvironment.setFrameDuration(dt);
    auto& network = mClient->network();
    mPresenter->beforeInput();
    mInputManager->update(dt, network.phase() != LuaV2::NetworkService::Phase::Playing, false);
    if (!mWindowManager->isWindowVisible())
    {
        mSoundManager->pausePlayback();
        return false;
    }
    mSoundManager->resumePlayback();
    if (mUseSound)
        mSoundManager->update(dt);
    mClient->dispatchInput();
    mStateManager->update();
    network.advanceScene(*mClient, dt, mInputManager->takeActions(), mInputManager->frameLook());
    mClient->updateNetwork(dt);
    network.syncWorld(*mStateManager, *mClient);
    mWorld->getTimeManager()->updateIsPaused(network.pauseRequested(mClient->ui()));
    mUnrefQueue->flush(*mWorkQueue);
    mViewer->update();
    mClient->preRender(dt, {});
    mViewer->present();
    return true;
}

// Initialise and enter main loop.
void NUMIDIUM::Engine::go()
{
    assert(!mContentFiles.empty());

    Log(Debug::Info) << "OSG version: " << osgGetVersion();
    const int sdlVersion = SDL_GetVersion();
    Log(Debug::Info) << "SDL version: " << SDL_VERSIONNUM_MAJOR(sdlVersion) << "." << SDL_VERSIONNUM_MINOR(sdlVersion)
                     << "." << SDL_VERSIONNUM_MICRO(sdlVersion);

    Misc::Rng::init(mRandomSeed);

    Settings::ShaderManager::get().load(mCfgMgr.getUserConfigPath() / "shaders.yaml");

    MWClass::registerClasses();

    // Create encoder
    mEncoder = std::make_unique<ToUTF8::Utf8Encoder>(mEncoding);

    if (!mPresenter)
        throw std::logic_error("A Vulkan presenter is required");

    mViewer = new SceneUtil::FrameLoop(mPresenter, MWRender::Mask_GUI, MWRender::sUiOnlyMask);

    mEnvironment.setFrameRateLimit(Settings::video().mFramerateLimit);

    prepareEngine();

#ifdef _WIN32
    const auto* statsFile = _wgetenv(L"NUMIDIUM_OSG_STATS_FILE");
#else
    const auto* statsFile = std::getenv("NUMIDIUM_OSG_STATS_FILE");
#endif

    std::filesystem::path path;
    if (statsFile != nullptr)
        path = statsFile;

    std::ofstream stats;
    if (!path.empty())
    {
        stats.open(path, std::ios_base::out);
        if (stats.is_open())
            Log(Debug::Info) << "OSG stats will be written to: " << path;
        else
            Log(Debug::Warning) << "Failed to open file to write OSG stats \"" << path
                                << "\": " << std::generic_category().message(errno);
    }

    if (stats.is_open())
        for (const char* group : { "frame_rate", "engine", "resource", "update" })
            mViewer->getViewerStats()->collectStats(group, true);

    // Replica sessions start through the application scripts, including skip-menu startup.
    if (mClient->network().usesReplicaScene())
        mInputManager->useScriptedControls();
    else if (mSkipMenu)
    {
        mStateManager->newGame(!mNewGame);
    }

    // Start the main rendering loop
    MWWorld::DateTimeManager& timeManager = *mWorld->getTimeManager();
    Misc::FrameRateLimiter frameRateLimiter = Misc::makeFrameRateLimiter(mEnvironment.getFrameRateLimit());
    const std::chrono::steady_clock::duration maxSimulationInterval(std::chrono::milliseconds(200));
    while (!mStateManager->hasQuitRequest())
    {
        const double dt = std::chrono::duration_cast<std::chrono::duration<double>>(
                              std::min(frameRateLimiter.getLastFrameDuration(), maxSimulationInterval))
                              .count()
            * timeManager.getSimulationTimeScale();

        mViewer->advance(timeManager.getRenderingSimulationTime());

        const unsigned frameNumber = mViewer->getFrameStamp()->getFrameNumber();

        if (mClient->network().usesReplicaScene())
        {
            if (!applicationFrame(static_cast<float>(dt)))
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            else if (mClient->network().phase() == LuaV2::NetworkService::Phase::Playing && !timeManager.isPaused())
                timeManager.setRenderingSimulationTime(timeManager.getRenderingSimulationTime() + dt);
            frameRateLimiter.limit();
            continue;
        }

        if (!frame(frameNumber, static_cast<float>(dt)))
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            continue;
        }
        timeManager.updateIsPaused(
            mClient->network().pauseRequested(mClient->ui()));
        if (!timeManager.isPaused())
        {
            timeManager.setSimulationTime(timeManager.getSimulationTime() + dt);
            timeManager.setRenderingSimulationTime(timeManager.getRenderingSimulationTime() + dt);
        }

        if (stats)
        {
            // The delay is required because rendering happens in parallel to the main thread and stats from there is
            // available with delay.
            constexpr unsigned statsReportDelay = 3;
            if (frameNumber >= statsReportDelay)
            {
                // Viewer frame number can be different from frameNumber because of loading screens which render new
                // frames inside a simulation frame.
                const unsigned currentFrameNumber = mViewer->getFrameStamp()->getFrameNumber();
                for (unsigned i = frameNumber; i <= currentFrameNumber; ++i)
                    reportStats(i - statsReportDelay, *mViewer, stats);
            }
        }

        frameRateLimiter.limit();
    }

    if (mLuaWorker)
        mLuaWorker->join();

    // Save user settings
    SDLUtil::rememberWindow(mWindow);
    Settings::Manager::saveUser(mCfgMgr.getUserConfigPath() / "settings.cfg");
    Settings::ShaderManager::get().save();
    mLuaManager->savePermanentStorage(mCfgMgr.getUserConfigPath());
}

void NUMIDIUM::Engine::setCompileAll(bool all)
{
    mCompileAll = all;
}

void NUMIDIUM::Engine::setCompileAllDialogue(bool all)
{
    mCompileAllDialogue = all;
}

void NUMIDIUM::Engine::setSoundUsage(bool soundUsage)
{
    mUseSound = soundUsage;
}

void NUMIDIUM::Engine::setEncoding(const ToUTF8::FromType& encoding)
{
    mEncoding = encoding;
}

void NUMIDIUM::Engine::setStartupScript(const std::filesystem::path& path)
{
    mStartupScript = path;
}

void NUMIDIUM::Engine::setActivationDistanceOverride(int distance)
{
    mActivationDistanceOverride = distance;
}

void NUMIDIUM::Engine::setWarningsMode(int mode)
{
    mWarningsMode = mode;
}

void NUMIDIUM::Engine::enableFontExport(bool exportFonts)
{
    mExportFonts = exportFonts;
}

void NUMIDIUM::Engine::setRandomSeed(unsigned int seed)
{
    mRandomSeed = seed;
}
