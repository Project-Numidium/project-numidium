#ifndef NUMIDIUM_MWRENDER_POSTPROCESSOR_H
#define NUMIDIUM_MWRENDER_POSTPROCESSOR_H

#include <memory>
#include <optional>
#include <string>
#include <unordered_set>
#include <vector>

#include <components/debug/debuglog.hpp>
#include <components/fx/technique.hpp>

namespace Resource
{
    class ResourceSystem;
}

namespace MWRender
{
    // Effect metadata and script/HUD configuration. GPU passes belong to the Vulkan renderer.
    class PostProcessor
    {
    public:
        using TechniqueList = std::vector<std::shared_ptr<Fx::Technique>>;

        enum Status
        {
            Status_Error,
            Status_Toggled,
            Status_Unchanged
        };

        PostProcessor(Resource::ResourceSystem& resources, int width, int height);
        void update(int width, int height);

        const TechniqueList& getTechniques() { return mTechniques; }

        const TechniqueList& getTemplates() const { return mTemplates; }

        const auto& getTechniqueFiles() const { return mTechniqueFiles; }

        Status enableTechnique(std::shared_ptr<Fx::Technique> technique, std::optional<int> location = std::nullopt);

        Status disableTechnique(std::shared_ptr<Fx::Technique> technique);

        template <class T>
        void setUniform(std::shared_ptr<Fx::Technique> technique, const std::string& name, const T& value)
        {
            if (!isEnabled())
                return;

            auto it = technique->findUniform(name);

            if (it == technique->getUniformMap().end())
                return;

            if ((*it)->mStatic)
            {
                Log(Debug::Warning) << "Attempting to set a configuration variable [" << name << "] as a uniform";
                return;
            }

            (*it)->setValue(value);
        }

        std::optional<size_t> getUniformSize(std::shared_ptr<Fx::Technique> technique, const std::string& name)
        {
            auto it = technique->findUniform(name);

            if (it == technique->getUniformMap().end())
                return std::nullopt;

            return (*it)->getNumElements();
        }

        bool isTechniqueEnabled(const std::shared_ptr<Fx::Technique>& technique) const;

        void toggleMode();

        std::shared_ptr<Fx::Technique> loadTechnique(VFS::Path::NormalizedView path, bool loadNextFrame = false);
        std::shared_ptr<Fx::Technique> loadTechnique(std::string_view name, bool loadNextFrame = false);

        TechniqueList getChain();

        bool isEnabled() const { return mUsePostProcessing; }

        void disable();

        void enable();

        void disableDynamicShaders();

        void triggerShaderReload();

        bool mEnableLiveReload = false;

        void loadChain();
        void saveChain();

    private:
        void populateTechniqueFiles();

        void updateLiveReload();

        TechniqueList mTechniques;
        TechniqueList mTemplates;
        TechniqueList mQueuedTemplates;

        std::unordered_set<VFS::Path::Normalized, VFS::Path::Hash, std::equal_to<>> mTechniqueFiles;

        Resource::ResourceSystem& mResources;
        const VFS::Manager* mVFS;
        int mWidth;
        int mHeight;
        bool mTriggerShaderReload = false;
        bool mUsePostProcessing;
    };
}

#endif
