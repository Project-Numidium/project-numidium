#include "postprocessor.hpp"

#include <algorithm>
#include <chrono>
#include <thread>

#include <components/misc/pathhelpers.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/settings/values.hpp>
#include <components/vfs/manager.hpp>
#include <components/vfs/recursivedirectoryiterator.hpp>

namespace MWRender
{
    PostProcessor::PostProcessor(Resource::ResourceSystem& resources, int width, int height)
        : mResources(resources)
        , mVFS(resources.getVFS())
        , mWidth(width)
        , mHeight(height)
        , mUsePostProcessing(Settings::postProcessing().mEnabled)
    {
        populateTechniqueFiles();
        if (mUsePostProcessing)
            loadChain();
    }

    void PostProcessor::populateTechniqueFiles()
    {
        for (const auto& path : mVFS->getRecursiveDirectoryIterator(Fx::Technique::sSubdir))
        {
            std::string_view fileExt = Misc::getFileExtension(path);
            if (path.parent().parent().empty() && fileExt == Fx::Technique::sExt)
            {
                mTechniqueFiles.emplace(path);
            }
        }
    }

    void PostProcessor::enable()
    {
        loadChain();
        mUsePostProcessing = true;
    }

    void PostProcessor::disable()
    {
        mUsePostProcessing = false;
    }

    void PostProcessor::updateLiveReload()
    {
        if (!mEnableLiveReload && !mTriggerShaderReload)
            return;

        mTriggerShaderReload = false; // Done only once

        for (auto& technique : mTechniques)
        {
            if (technique->getStatus() == Fx::Technique::Status::File_Not_exists)
                continue;

            const auto lastWriteTime = mVFS->getLastModified(technique->getFileName());
            const bool isDirty = technique->setLastModificationTime(lastWriteTime);

            if (!isDirty)
                continue;

            // TODO: Temporary workaround to avoid conflicts with external programs saving the file, especially
            // problematic on Windows.
            //       If we move to a file watcher using native APIs this should be removed.
            std::this_thread::sleep_for(std::chrono::milliseconds(5));

            if (technique->compile())
                Log(Debug::Info) << "Reloaded technique : " << technique->getFileName();
        }
    }

    void PostProcessor::update(int width, int height)
    {
        mWidth = width;
        mHeight = height;
        while (!mQueuedTemplates.empty())
        {
            mTemplates.push_back(std::move(mQueuedTemplates.back()));

            mQueuedTemplates.pop_back();
        }

        updateLiveReload();
    }

    PostProcessor::Status PostProcessor::enableTechnique(
        std::shared_ptr<Fx::Technique> technique, std::optional<int> location)
    {
        if (technique->getLocked() || (location.has_value() && location.value() < 0))
            return Status_Error;

        disableTechnique(technique);

        size_t pos = std::min(
            static_cast<size_t>(location.value_or(static_cast<int>(mTechniques.size()))), mTechniques.size());

        mTechniques.insert(mTechniques.begin() + pos, technique);

        return Status_Toggled;
    }

    PostProcessor::Status PostProcessor::disableTechnique(std::shared_ptr<Fx::Technique> technique)
    {
        if (technique->getLocked())
            return Status_Error;

        auto it = std::find(mTechniques.begin(), mTechniques.end(), technique);
        if (it == std::end(mTechniques))
            return Status_Unchanged;

        mTechniques.erase(it);

        return Status_Toggled;
    }

    bool PostProcessor::isTechniqueEnabled(const std::shared_ptr<Fx::Technique>& technique) const
    {
        if (auto it = std::find(mTechniques.begin(), mTechniques.end(), technique); it == mTechniques.end())
            return false;

        return technique->isValid();
    }

    std::shared_ptr<Fx::Technique> PostProcessor::loadTechnique(std::string_view name, bool loadNextFrame)
    {
        VFS::Path::Normalized path = Fx::Technique::makeFileName(name);
        return loadTechnique(VFS::Path::NormalizedView(path), loadNextFrame);
    }

    std::shared_ptr<Fx::Technique> PostProcessor::loadTechnique(VFS::Path::NormalizedView path, bool loadNextFrame)
    {
        for (const auto& technique : mTemplates)
            if (technique->getFileName() == path)
                return technique;

        for (const auto& technique : mQueuedTemplates)
            if (technique->getFileName() == path)
                return technique;

        std::string name;
        if (mTechniqueFiles.contains(path))
            name = mVFS->getStem(path);
        else
            name = path.stem();

        auto technique = std::make_shared<Fx::Technique>(
            *mVFS, *mResources.getImageManager(), path, std::move(name), mWidth, mHeight, false, false);

        technique->compile();

        if (technique->getStatus() != Fx::Technique::Status::File_Not_exists)
            technique->setLastModificationTime(mVFS->getLastModified(path));

        if (loadNextFrame)
        {
            mQueuedTemplates.push_back(technique);
            return technique;
        }

        mTemplates.push_back(std::move(technique));

        return mTemplates.back();
    }

    PostProcessor::TechniqueList PostProcessor::getChain()
    {
        return mTechniques;
    }

    void PostProcessor::loadChain()
    {
        mTechniques.clear();
        for (const std::string& techniqueName : Settings::postProcessing().mChain.get())
        {
            if (techniqueName.empty())
                continue;

            mTechniques.push_back(loadTechnique(techniqueName));
        }
    }

    void PostProcessor::saveChain()
    {
        std::vector<std::string> chain;

        for (const auto& technique : mTechniques)
        {
            if (technique->getDynamic() || technique->getInternal())
                continue;
            chain.push_back(technique->getName());
        }

        Settings::postProcessing().mChain.set(chain);
    }

    void PostProcessor::toggleMode()
    {
        for (auto& technique : mTemplates)
        {
            if (technique->getStatus() == Fx::Technique::Status::File_Not_exists)
                continue;
            technique->compile();
        }
    }

    void PostProcessor::disableDynamicShaders()
    {
        std::erase_if(mTechniques, [](const auto& technique) { return technique->getDynamic(); });
    }

    void PostProcessor::triggerShaderReload()
    {
        mTriggerShaderReload = true;
    }
}
