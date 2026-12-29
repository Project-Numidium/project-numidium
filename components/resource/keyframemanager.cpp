#include "keyframemanager.hpp"

#include <components/asset/collada.hpp>
#include <components/debug/debuglog.hpp>
#include <components/misc/strings/conversion.hpp>
#include <components/vfs/manager.hpp>

#include "objectcache.hpp"

namespace Resource
{
    namespace
    {
        std::string parseTextKey(const std::string& line)
        {
            const std::size_t spacePos = line.find_last_of(' ');
            if (spacePos != std::string::npos)
                return line.substr(0, spacePos);
            return {};
        }

        double parseTimeSignature(std::string_view line)
        {
            const std::size_t spacePos = line.find_last_of(' ');
            double time = 0.0;
            if (spacePos != std::string_view::npos && spacePos + 1 < line.size())
                time = Misc::StringUtils::toNumeric<double>(line.substr(spacePos + 1), time);
            return time;
        }
    }

    KeyframeManager::KeyframeManager(
        const VFS::Manager* vfs, double expiryDelay, const ToUTF8::StatelessUtf8Encoder* encoder)
        : ResourceManager(vfs, expiryDelay)
        , mEncoder(encoder)
    {
    }

    std::shared_ptr<const SceneUtil::KeyframeHolder> KeyframeManager::get(VFS::Path::NormalizedView name)
    {
        if (std::shared_ptr<const SceneUtil::KeyframeHolder> cached = mCache->getRefFromObjectCache(name))
            return cached;

        auto loaded = std::make_shared<SceneUtil::KeyframeHolder>();
        constexpr VFS::Path::ExtensionView kf("kf");
        if (name.extension() == kf)
        {
            auto file = std::make_shared<Nif::NIFFile>(name);
            Nif::Reader reader(*file, mEncoder);
            reader.parse(mVFS->get(name));
            Nif::readKeyframes(
                *file, loaded->mTextKeys, [&](const std::string& node, const Nif::NiKeyframeController* key) {
                    return loaded->mTracks.try_emplace(node, key).second;
                });
        }
        else if (name.extension() == VFS::Path::ExtensionView("dae"))
        {
            auto clips = readClips(Asset::readCollada(name.value(), *mVFS->get(name)));
            for (const auto& clip : *clips)
                for (const auto& [node, keys] : clip.mChannels)
                    loaded->mTracks.try_emplace(node, clips, node);

            VFS::Path::Normalized path(name);
            path.changeExtension(VFS::Path::ExtensionView("txt"));
            if (auto keys = mVFS->find(path))
            {
                std::string line;
                while (std::getline(*keys, line))
                    loaded->mTextKeys.emplace(static_cast<float>(parseTimeSignature(line)), parseTextKey(line));
            }
            else if (!loaded->mTracks.empty())
                Log(Debug::Warning) << "Text key file is not found: " << path;
        }
        mCache->addEntryToObjectCache(name.value(), loaded);
        return loaded;
    }

    void KeyframeManager::reportStats(unsigned int frameNumber, Misc::FrameStats* stats) const
    {
        Resource::reportStats("Keyframe", frameNumber, mCache->getStats(), *stats);
    }

}
