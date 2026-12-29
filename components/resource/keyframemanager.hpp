#ifndef NUMIDIUM_COMPONENTS_KEYFRAMEMANAGER_H
#define NUMIDIUM_COMPONENTS_KEYFRAMEMANAGER_H

#include <memory>
#include <string>

#include <components/sceneutil/keyframe.hpp>

#include "resourcemanager.hpp"

namespace ToUTF8
{
    class StatelessUtf8Encoder;
}

namespace Resource
{
    /// @brief Managing of keyframe resources
    /// @note May be used from any thread.
    class KeyframeManager : public ResourceManager<std::shared_ptr<const SceneUtil::KeyframeHolder>>
    {
    public:
        explicit KeyframeManager(
            const VFS::Manager* vfs, double expiryDelay, const ToUTF8::StatelessUtf8Encoder* encoder);
        ~KeyframeManager() = default;

        /// Retrieve a read-only keyframe resource by name (case-insensitive).
        /// @note Throws an exception if the resource is not found.
        std::shared_ptr<const SceneUtil::KeyframeHolder> get(VFS::Path::NormalizedView name);

        void reportStats(unsigned int frameNumber, Misc::FrameStats* stats) const override;

    private:
        const ToUTF8::StatelessUtf8Encoder* mEncoder;
    };

}

#endif
