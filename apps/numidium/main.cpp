#include <components/debug/debugging.hpp>
#include <components/fallback/fallback.hpp>
#include <components/fallback/validate.hpp>
#include <components/files/configurationmanager.hpp>
#include <components/misc/osgpluginchecker.hpp>
#include <components/misc/rng.hpp>
#include <components/platform/platform.hpp>
#include <components/version/version.hpp>

#include "mwgui/debugwindow.hpp"

#include "engine.hpp"
#include "options.hpp"

#include "mwrender/vsgwindow.hpp"
#ifdef NUMIDIUM_ENABLE_VSG
#include "mwrender/vsgui.hpp"
#endif

#include <boost/program_options/variables_map.hpp>

#if defined(_WIN32)
#include <components/misc/windows.hpp>
// makes __argc and __argv available on windows
#include <cstdlib>

extern "C" __declspec(dllexport) DWORD AmdPowerXpressRequestHighPerformance = 0x00000001;
#endif

#include <filesystem>

#if (defined(__APPLE__) || defined(__linux) || defined(__unix) || defined(__posix))
#include <unistd.h>
#endif

// A standalone interior inspection bypasses the normal game startup.
enum class Startup
{
    Exit,
    Error,
    Client,
    VulkanPreview,
};

Startup parseOptions(
    int argc, char** argv, NUMIDIUM::Engine& engine, Files::ConfigurationManager& cfgMgr, MWRender::VsgOptions& preview)
{
    // Create a local alias for brevity
    namespace bpo = boost::program_options;
    typedef std::vector<std::string> StringsVector;

    bpo::options_description desc = Numidium::makeOptionsDescription();
    bpo::variables_map variables;

    Files::parseArgs(argc, argv, variables, desc);
    bpo::notify(variables);

    if (variables.count("help"))
    {
        Debug::getRawStdout() << desc << std::endl;
        return Startup::Exit;
    }

    if (variables.count("version"))
    {
        Debug::getRawStdout() << Version::getNumidiumVersionDescription() << std::endl;
        return Startup::Exit;
    }

    cfgMgr.processPaths(variables, std::filesystem::current_path());

    cfgMgr.readConfiguration(variables, desc);

    Debug::setupLogging(cfgMgr.getLogPath(), "Numidium");
    Log(Debug::Info) << Version::getNumidiumVersionDescription();

    Settings::Manager::load(cfgMgr);

    const auto& renderer = variables["renderer"].as<std::string>();
    const bool smokeTest = variables.count("vsg-smoke-test") != 0;
    const bool vulkan = renderer == "vulkan" || renderer == "vsg";
    if (!vulkan && (renderer != "opengl" || smokeTest || variables.count("vsg-camera")))
    {
        Log(Debug::Error) << "Expected --renderer=opengl or --renderer=vulkan. "
                          << "Using --vsg-smoke-test or --vsg-camera requires the Vulkan renderer.";
        return Startup::Error;
    }

    const bool inspect = smokeTest || variables.count("vsg-camera")
        || (!variables["skip-menu"].as<bool>() && !variables["start"].as<std::string>().empty());
#ifndef NUMIDIUM_ENABLE_VSG
    if (vulkan)
    {
        Log(Debug::Error) << "Vulkan support is disabled. Configure with -DNUMIDIUM_ENABLE_VSG=ON "
                             "or use --renderer=opengl.";
        return Startup::Error;
    }
#endif
    if (!vulkan || !inspect)
        MWGui::DebugWindow::startLogRecording();

    engine.setGrabMouse(!variables["no-grab"].as<bool>());

    // Font encoding settings
    std::string encoding(variables["encoding"].as<std::string>());
    Log(Debug::Info) << ToUTF8::encodingUsingMessage(encoding);
    engine.setEncoding(ToUTF8::calculateEncoding(encoding));

    Files::PathContainer dataDirs(asPathContainer(variables["data"].as<Files::MaybeQuotedPathContainer>()));

    Files::PathContainer::value_type local(variables["data-local"]
                                               .as<Files::MaybeQuotedPathContainer::value_type>()
                                               .u8string()); // This call to u8string is redundant, but required to
                                                             // build on MSVC 14.26 due to implementation bugs.
    if (!local.empty())
        dataDirs.push_back(std::move(local));

    cfgMgr.filterOutNonExistingPaths(dataDirs);

    engine.setResourceDir(variables["resources"]
                              .as<Files::MaybeQuotedPath>()
                              .u8string()); // This call to u8string is redundant, but required to build on MSVC 14.26
                                            // due to implementation bugs.
    engine.setDataDirs(dataDirs);

    // fallback archives
    StringsVector archives = variables["fallback-archive"].as<StringsVector>();
    for (StringsVector::const_iterator it = archives.begin(); it != archives.end(); ++it)
    {
        engine.addArchive(*it);
    }

    StringsVector content = variables["content"].as<StringsVector>();
    if (vulkan && inspect)
    {
        preview.mSmokeTest = smokeTest;
        preview.mScreenshots = cfgMgr.getScreenshotPath();
        preview.mData = std::move(dataDirs);
        preview.mArchives = std::move(archives);
        preview.mContent = std::move(content);
        preview.mCell = variables["start"].as<std::string>();
        preview.mEncoding = encoding;
        if (variables.count("vsg-camera"))
            preview.mCamera = variables["vsg-camera"].as<std::string>();
        return Startup::VulkanPreview;
    }
    if (content.empty())
    {
        Log(Debug::Error) << "No content file given (esm/esp, nor ngame/naddon). Aborting...";
        return Startup::Exit;
    }
    engine.addContentFile("builtin.nscripts");
    std::set<std::string> contentDedupe{ "builtin.nscripts" };
    for (const auto& contentFile : content)
    {
        if (!contentDedupe.insert(contentFile).second)
        {
            Log(Debug::Error) << "Content file specified more than once: " << contentFile << ". Aborting...";
            return Startup::Exit;
        }
    }

    for (auto& file : content)
    {
        engine.addContentFile(file);
    }

    StringsVector groundcover = variables["groundcover"].as<StringsVector>();
    for (auto& file : groundcover)
    {
        engine.addGroundcoverFile(file);
    }

    if (variables.count("lua-scripts"))
    {
        Log(Debug::Warning) << "Lua scripts have been specified via the old lua-scripts option and will not be loaded. "
                               "Please update them to a version which uses the new nscripts format.";
    }

    // startup-settings
    engine.setCell(variables["start"].as<std::string>());
    engine.setSkipMenu(variables["skip-menu"].as<bool>(), variables["new-game"].as<bool>());
    if (!variables["skip-menu"].as<bool>() && variables["new-game"].as<bool>())
        Log(Debug::Warning) << "Warning: new-game used without skip-menu -> ignoring it";

    // scripts
    engine.setCompileAll(variables["script-all"].as<bool>());
    engine.setCompileAllDialogue(variables["script-all-dialogue"].as<bool>());
    engine.setStartupScript(variables["script-run"].as<std::string>());
    engine.setWarningsMode(variables["script-warn"].as<int>());

    // other settings
    Fallback::Map::init(variables["fallback"].as<Fallback::FallbackMap>().mMap);
    engine.setSoundUsage(!variables["no-sound"].as<bool>());
    engine.setActivationDistanceOverride(variables["activate-dist"].as<int>());
    engine.enableFontExport(variables["export-fonts"].as<bool>());
    engine.setRandomSeed(variables["random-seed"].as<unsigned int>());

#ifdef NUMIDIUM_ENABLE_VSG
    if (vulkan)
        engine.setUiPresenter(MWRender::createVsgUi(cfgMgr.getScreenshotPath()).get());
#endif
    return Startup::Client;
}

namespace
{
    class OSGLogHandler : public osg::NotifyHandler
    {
        void notify(osg::NotifySeverity severity, const char* msg) override
        {
            // Copy, because osg logging is not thread safe.
            std::string msgCopy(msg);
            if (msgCopy.empty())
                return;

            Debug::Level level;
            switch (severity)
            {
                case osg::ALWAYS:
                case osg::FATAL:
                    level = Debug::Error;
                    break;
                case osg::WARN:
                case osg::NOTICE:
                    level = Debug::Warning;
                    break;
                case osg::INFO:
                    level = Debug::Info;
                    break;
                case osg::DEBUG_INFO:
                case osg::DEBUG_FP:
                default:
                    level = Debug::Debug;
            }
            std::string_view s(msgCopy);
            if (s.size() < 1024)
                Log(level) << (s.back() == '\n' ? s.substr(0, s.size() - 1) : s);
            else
            {
                while (!s.empty())
                {
                    size_t lineSize = 1;
                    while (lineSize < s.size() && s[lineSize - 1] != '\n')
                        lineSize++;
                    Log(level) << s.substr(0, s[lineSize - 1] == '\n' ? lineSize - 1 : lineSize);
                    s = s.substr(lineSize);
                }
            }
        }
    };
}

int runApplication(int argc, char* argv[])
{
    Platform::init();

#ifdef __APPLE__
    setenv("OSG_GL_TEXTURE_STORAGE", "OFF", 0);
#endif

    osg::setNotifyHandler(new OSGLogHandler());
    Files::ConfigurationManager cfgMgr;
    std::unique_ptr<NUMIDIUM::Engine> engine = std::make_unique<NUMIDIUM::Engine>(cfgMgr);

    engine->setRecastMaxLogLevel(Debug::getRecastMaxLogLevel());

    MWRender::VsgOptions preview;
    const Startup startup = parseOptions(argc, argv, *engine, cfgMgr, preview);
    switch (startup)
    {
        case Startup::Exit:
            return 0;
        case Startup::Error:
            return 1;
        case Startup::VulkanPreview:
#ifdef NUMIDIUM_ENABLE_VSG
            return MWRender::runVsgWindow(preview);
#else
            return 1; // parseOptions already rejects Vulkan in OpenGL-only builds.
#endif
        case Startup::Client:
            if (!Misc::checkRequiredOSGPluginsArePresent())
                return 1;
            engine->go();
            return 0;
    }
    return 1;
}

#ifdef ANDROID
extern "C" int SDL_main(int argc, char** argv)
#else
int main(int argc, char** argv)
#endif
{
    return Debug::wrapApplication(&runApplication, argc, argv, "Numidium");
}

// Platform specific for Windows when there is no console built into the executable.
// Windows will call the WinMain function instead of main in this case, the normal
// main function is then called with the __argc and __argv parameters.
#if defined(_WIN32) && !defined(_CONSOLE)
int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nShowCmd)
{
    return main(__argc, __argv);
}
#endif
