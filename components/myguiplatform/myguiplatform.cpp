#include "myguiplatform.hpp"
#include <components/sceneutil/frameloop.hpp>

#include "myguidatamanager.hpp"
#include "myguiloglistener.hpp"
#include "myguirendermanager.hpp"

namespace MyGUIPlatform
{

    Platform::Platform(SceneUtil::FrameLoop* viewer, Resource::ImageManager* imageManager, const VFS::Manager* vfs,
        float uiScalingFactor, VFS::Path::NormalizedView resourcePath, const std::filesystem::path& logName)
        : mLogFacility(logName.empty() ? nullptr : std::make_unique<LogFacility>(logName, false))
        , mLogManager(std::make_unique<MyGUI::LogManager>())
        , mDataManager(std::make_unique<DataManager>(resourcePath, vfs))
        , mRenderManager(std::make_unique<RenderManager>(viewer, imageManager, uiScalingFactor))
    {
        if (mLogFacility != nullptr)
            mLogManager->addLogSource(mLogFacility->getSource());

        mRenderManager->initialise();
    }

    Platform::~Platform() = default;

    void Platform::shutdown()
    {
        mRenderManager->shutdown();
    }

    RenderManager* Platform::getRenderManagerPtr()
    {
        return mRenderManager.get();
    }

    DataManager* Platform::getDataManagerPtr()
    {
        return mDataManager.get();
    }

}
