#include <components/misc/convert.hpp>

#include "content.hpp"
#include <components/luav2/gameidentity.hpp>

#include <components/esm/format.hpp>
#include <components/lua/binding.hpp>
#include <components/luav2/bundle.hpp>
#include <components/luav2/recordcatalog.hpp>
#include <components/luav2/runtime.hpp>
#include <components/luav2/sessionrules.hpp>
#include <components/esmloader/recordloader.hpp>

#include <algorithm>
#include <array>
#include <fstream>
#include <limits>
#include <memory>
#include <set>
#include <stdexcept>

#include <boost/program_options.hpp>
#include <openssl/evp.h>

#include <components/esmloader/actorbounds.hpp>
#include <components/esmloader/cellcollision.hpp>
#include <components/esmloader/worldcontent.hpp>
#include <components/files/collections.hpp>
#include <components/files/configfileparser.hpp>
#include <components/files/configurationmanager.hpp>
#include <components/files/conversion.hpp>
#include <components/files/openfile.hpp>
#include <components/misc/pathhelpers.hpp>
#include <components/nif/niffile.hpp>
#include <components/nif/node.hpp>
#include <components/nif/animation.hpp>
#include <components/nif/extra.hpp>
#include <components/misc/strings/algorithm.hpp>
#include <components/debug/debuglog.hpp>
#include <cmath>
#include <components/misc/strings/lower.hpp>
#include <components/toutf8/toutf8.hpp>
#include <components/vfs/manager.hpp>
#include <components/vfs/registerarchives.hpp>

namespace Network::Content
{
    namespace
    {
        // Retain transforms and tracks only. Servers need no geometry or render scene.
        struct TimedTrack
        {
            explicit TimedTrack(const Nif::NiKeyframeController* key)
                : mTrack(key)
                , mTime(key)
            {
            }

            Nif::TransformTrack mTrack;
            Nif::ControllerTime mTime;
        };

        using Clip = std::map<std::string, TimedTrack>;

        struct Joint
        {
            std::string mName;
            Nif::NiTransform mBind;
            int mParent;
            std::optional<TimedTrack> mEmbedded;
            const TimedTrack* mExternal;
        };

        using Skeleton = std::vector<Joint>;

        void addJoint(Skeleton& result, const Nif::NiNode& node, int parent, unsigned depth,
            const Clip& clip)
        {
            if (depth > 256 || result.size() >= 65536)
                throw std::runtime_error("Invalid attachment hierarchy");
            const int index = static_cast<int>(result.size());
            auto& joint = result.emplace_back(Joint{ node.mName, node.mTransform, parent, {}, {} });
            for (const auto& [name, track] : clip)
                if (Misc::StringUtils::ciEqual(name, node.mName))
                {
                    joint.mExternal = &track;
                    break;
                }
            unsigned count = 0;
            for (auto ctrl = node.mController; !ctrl.empty() && count++ < 256; ctrl = ctrl->mNext)
            {
                const auto* key = dynamic_cast<const Nif::NiKeyframeController*>(ctrl.getPtr());
                if (!key || !key->isActive() || (key->mData.empty() && key->mInterpolator.empty())
                    || (!key->mInterpolator.empty() && key->mInterpolator->mRecordType != Nif::RC_NiTransformInterpolator))
                    continue;
                joint.mEmbedded.emplace(key);
                break;
            }
            for (const auto& child : node.mChildren)
                if (!child.empty())
                    if (auto* next = dynamic_cast<const Nif::NiNode*>(&child.get()))
                        addJoint(result, *next, index, depth + 1, clip);
        }

        struct AttachmentSampler
        {
            const VFS::Manager& mVfs;
            std::shared_ptr<Clip> mClip;
            std::map<std::string, Skeleton> mModels;

            const Skeleton& model(std::string_view name)
            {
                const VFS::Path::Normalized path(name);
                auto [entry, inserted] = mModels.try_emplace(std::string(path.value()));
                auto& joints = entry->second;
                if (inserted)
                {
                    try
                    {
                        if (auto stream = mVfs.find(path))
                        {
                            Nif::NIFFile file(path);
                            Nif::Reader(file, nullptr).parse(std::move(stream));
                            const Nif::FileView view(file);
                            for (size_t i = 0; i < view.numRoots(); ++i)
                                if (auto* root = dynamic_cast<const Nif::NiNode*>(view.getRoot(i)))
                                    addJoint(joints, *root, -1, 0, *mClip);
                        }
                    }
                    catch (const std::exception& error)
                    {
                        joints.clear();
                        Log(Debug::Warning) << "Cannot read attachment model " << name << ": " << error.what();
                    }
                }
                return joints;
            }

            bool append(glm::mat4& result, std::string_view name, std::string_view bone, float time, bool animate)
            {
                const auto& joints = model(name);
                auto found = std::find_if(joints.begin(), joints.end(),
                    [&](const Joint& joint) { return Misc::StringUtils::ciEqual(joint.mName, bone); });
                if (found == joints.end())
                    return false;
                for (int i = static_cast<int>(found - joints.begin()); i >= 0; i = joints[i].mParent)
                {
                    const auto& joint = joints[i];
                    auto transform = joint.mBind;
                    auto local = transform.matrix();
                    const auto* controller = animate && joint.mExternal ? joint.mExternal
                        : joint.mEmbedded ? &*joint.mEmbedded : nullptr;
                    if (controller)
                    {
                        const auto pose = controller->mTrack.sample(controller->mTime.calculate(time));
                        transform.mScale = pose.mScale.value_or(transform.mScale);
                        local = transform.matrix();
                        if (pose.mRotation)
                        {
                            local = glm::mat4_cast(glm::quat(glm::normalize(*pose.mRotation)));
                            local = glm::scale(local, glm::vec3(transform.mScale));
                        }
                        local[3] = glm::vec4(pose.mTranslation.value_or(Misc::Convert::toGlm(transform.mTranslation)), 1.f);
                    }
                    result = local * result;
                }
                return true;
            }

            std::optional<LuaV2::Point> operator()(float time, std::string_view actor, std::string_view bone,
                std::string_view part, std::string_view socket, float partTime)
            {
                glm::mat4 matrix(1.f);
                if ((!part.empty() && !append(matrix, part, socket, partTime, false))
                    || !append(matrix, actor, bone, time, true))
                    return std::nullopt;
                const auto p = Misc::Convert::fromGlm(glm::vec3(matrix[3]));
                if (!std::isfinite(p.length2()))
                    return std::nullopt;
                return LuaV2::Point{ p.x(), p.y(), p.z() };
            }
        };

        LuaV2::World::AnimationKeys loadAnimationKeys(const VFS::Manager& vfs, std::string_view name)
        {
            LuaV2::World::AnimationKeys result;
            const VFS::Path::Normalized path(name);
            if (!path.value().ends_with(".kf"))
                return result;
            try
            {
                auto stream = vfs.find(path);
                if (!stream)
                    return result;
                Nif::NIFFile file(path);
                Nif::Reader(file, nullptr).parse(std::move(stream));
                // Gamebryo stores the markers directly on the controller sequence.
                // Older KF files group their keys on a sequence stream helper.
                for (const auto* root : file.mRoots)
                {
                    const auto* sequence = dynamic_cast<const Nif::NiControllerSequence*>(root);
                    if (!sequence)
                        continue;
                    if (const auto* keys = dynamic_cast<const Nif::NiTextKeyExtraData*>(sequence->mTextKeys.getPtr()))
                        for (const auto& key : keys->mList)
                            if (std::isfinite(key.mTime))
                                result.mEvents.emplace_back(key.mTime, key.mText);
                    return result;
                }
                auto clip = std::make_shared<Clip>();
                SceneUtil::TextKeyMap textKeys;
                Nif::readKeyframes(file, textKeys, [&](const std::string& node, const Nif::NiKeyframeController* key) {
                    return clip->try_emplace(node, key).second;
                });
                result.mSampleAttachment = AttachmentSampler{ vfs, clip, {} };
                for (const auto& [time, text] : textKeys)
                {
                    if (!std::isfinite(time))
                        continue;
                    result.mEvents.emplace_back(time, text);
                    const auto separator = text.find(": ");
                    if (separator != std::string::npos)
                        result.mGroups[text.substr(0, separator)][text.substr(separator + 2)] = time;
                }
                result.mVelocity = [clip](std::string_view bone, float start, float stop) {
                    for (const auto& [name, controller] : *clip)
                    {
                        if (!Misc::StringUtils::ciEqual(name, bone))
                            continue;
                        const auto delta = controller.mTrack.getTranslation(stop) - controller.mTrack.getTranslation(start);
                        return std::hypot(delta.x(), delta.y()) / (stop - start);
                    }
                    return 0.f;
                };
            }
            catch (const std::exception& error)
            {
                Log(Debug::Warning) << "Cannot read animation keys for " << name << ": " << error.what();
            }
            return result;
        }
    }

    namespace
    {
        class Sha256
        {
        public:
            Sha256()
            {
                if (!mContext || EVP_DigestInit_ex(mContext.get(), EVP_sha256(), nullptr) != 1)
                    throw std::runtime_error("Could not initialize the content digest");
            }

            Sha256(const Sha256& other)
            {
                if (!mContext || EVP_MD_CTX_copy_ex(mContext.get(), other.mContext.get()) != 1)
                    throw std::runtime_error("Could not copy the content digest");
            }

            void add(const void* bytes, std::size_t size)
            {
                if (EVP_DigestUpdate(mContext.get(), bytes, size) != 1)
                    throw std::runtime_error("Could not update the content digest");
            }

            Network::ContentFingerprint finish()
            {
                Network::ContentFingerprint result{};
                unsigned int size = 0;
                if (EVP_DigestFinal_ex(mContext.get(), result.data(), &size) != 1 || size != result.size())
                    throw std::runtime_error("Could not finish the content digest");
                return result;
            }

        private:
            std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> mContext{ EVP_MD_CTX_new(), EVP_MD_CTX_free };
        };

        Network::ContentFingerprint hashFile(const std::filesystem::path& path)
        {
            auto stream = Files::openBinaryInputFileStream(path);
            stream->exceptions(std::ios::badbit);
            Sha256 digest;
            std::array<char, 32768> buffer;
            while (stream->read(buffer.data(), buffer.size()) || stream->gcount() != 0)
                digest.add(buffer.data(), static_cast<std::size_t>(stream->gcount()));
            return digest.finish();
        }
    }

    Config readConfig(const std::filesystem::path& path)
    {
        namespace bpo = boost::program_options;
        bpo::options_description options;
        options.add_options()("data", bpo::value<Files::MaybeQuotedPathContainer>()->composing())(
            "content", bpo::value<std::vector<std::string>>()->composing()->required())("fallback-archive",
            bpo::value<std::vector<std::string>>()->composing())("cell",
            bpo::value<std::vector<std::string>>()->composing()->required())(
            "exterior-radius", bpo::value<unsigned>()->default_value(1))(
            "trainers-training-skills-based-on-base-skill", bpo::value<bool>()->default_value(false))(
            "normalise-race-speed", bpo::value<bool>()->default_value(false))(
            "world-name", bpo::value<std::string>()->default_value(""))(
            "bind", bpo::value<std::string>()->default_value("127.0.0.1"))(
            "port", bpo::value<unsigned>()->default_value(25565))("world", bpo::value<std::string>());
        auto stream = Files::openBinaryInputFileStream(path);
        bpo::variables_map values;
        bpo::store(Files::parse_config_file(*stream, options), values);
        bpo::notify(values);

        Files::PathContainer directories;
        const auto parent = std::filesystem::absolute(path).parent_path();
        if (!values["data"].empty())
        {
            for (const auto& directory : values["data"].as<Files::MaybeQuotedPathContainer>())
            {
                const auto resolved = parent / directory;
                if (!std::filesystem::is_directory(resolved))
                    throw std::runtime_error("Invalid data directory " + Files::pathToUnicodeString(resolved));
                directories.push_back(resolved);
            }
        }
        if (directories.empty())
            directories.push_back(parent);

        Config config;
        config.mData.assign(directories.begin(), directories.end());
        if (!values["fallback-archive"].empty())
            config.mArchives = values["fallback-archive"].as<std::vector<std::string>>();
        if (!values["world"].empty())
        {
            config.mWorldId = WorldId::parse(values["world"].as<std::string>());
            if (!config.mWorldId)
                throw std::invalid_argument("Expected a world UUID in the server config");
        }
        const auto& cells = values["cell"].as<std::vector<std::string>>();
        config.mCell = cells.front();
        config.mWorldName = values["world-name"].as<std::string>();
        config.mBindAddress = values["bind"].as<std::string>();
        config.mExteriorRadius = values["exterior-radius"].as<unsigned>();
        config.mTrainBaseSkills = values["trainers-training-skills-based-on-base-skill"].as<bool>();
        config.mNormaliseRaceSpeed = values["normalise-race-speed"].as<bool>();
        config.mAdditionalCells.assign(cells.begin() + 1, cells.end());
        const auto port = values["port"].as<unsigned>();
        if (port == 0 || port > std::numeric_limits<std::uint16_t>::max() || config.mCell.empty())
            throw std::runtime_error("The server config requires a cell and a port between 1 and 65535");
        config.mPort = static_cast<std::uint16_t>(port);
        const Files::Collections collections(directories);
        const auto& names = values["content"].as<std::vector<std::string>>();
        if (names.empty() || names.size() > 255)
            throw std::runtime_error("Select between 1 and 255 content files");
        for (const auto& name : names)
        {
            if (name.find_first_of("/\\:") != std::string::npos || Misc::getFileExtension(name).empty())
                throw std::runtime_error("Expected a content filename: " + name);
            config.mContent.push_back(collections.getCollection(Misc::getFileExtension(name)).getPath(name));
        }
        return config;
    }

    std::string logicalName(const std::filesystem::path& path)
    {
        return Misc::StringUtils::lowerCase(Files::pathToUnicodeString(path.filename()));
    }

    std::string gameId(const std::vector<std::filesystem::path>& content)
    {
        std::vector<std::string> files;
        for (const auto& path : content)
            files.push_back(logicalName(path));
        return LuaV2::gameId(files);
    }

    static std::function<void(std::size_t, float)> fileProgress(const LoadProgress& progress, LoadStage stage)
    {
        if (!progress)
            return {};
        return [&progress, stage](std::size_t index, float fraction) {
            progress({ stage, static_cast<std::uint16_t>(index), fraction });
        };
    }

    static Manifest prepareSources(
        const std::vector<std::filesystem::path>& content, ContentFingerprint* saveFingerprint,
        std::shared_ptr<const LuaV2::RecordCatalog> records = {})
    {
        const auto sources = saveFingerprint ? LuaV2::SourceSet::All : LuaV2::SourceSet::ClientOnly;
        auto scripts = std::make_shared<LuaV2::Bundle>();
        Sha256 manifest;
        constexpr std::string_view version = "Project Numidium ordered content v1";
        manifest.add(version.data(), version.size());
        std::set<std::string> names;
        for (const auto& path : content)
        {
            const auto name = logicalName(path);
            if (!names.insert(name).second)
                throw std::runtime_error("Duplicate content file " + name);
            std::array<std::uint8_t, 4> size;
            Network::writeUnsigned(size.data(), static_cast<std::uint32_t>(name.size()));
            manifest.add(size.data(), size.size());
            manifest.add(name.data(), name.size());
            scripts->mContentNames.push_back(name);
            if (name.ends_with(".nscripts"))
            {
                const auto text = LuaV2::readSource(path);
                Sha256 hash;
                hash.add(text.data(), text.size());
                const auto digest = hash.finish();
                manifest.add(digest.data(), digest.size());
                LuaV2::addDeclarations(*scripts, path, text, sources);
                continue;
            }
            const auto digest = hashFile(path);
            manifest.add(digest.data(), digest.size());
        }
        // Keep the original TES3 manifest byte-for-byte. A policy change must invalidate
        // prediction compatibility even if all plugin and user script bytes are identical.
        if (const auto* rules = LuaV2::sessionRules(records))
        {
            Sha256 policy;
            policy.add(rules->mPath.data(), rules->mPath.size());
            policy.add(rules->mSource.data(), rules->mSource.size());
            const auto digest = policy.finish();
            manifest.add(digest.data(), digest.size());
        }
        // Saves retain the original digest of every source in declaration order. Peers agree on the
        // manifest and client-visible sources without needing a copy of private server code.
        Sha256 savedContent(manifest);
        for (const auto& source : scripts->mSources)
        {
            Sha256 hash;
            hash.add(source.mText.data(), source.mText.size());
            const auto digest = hash.finish();
            if (saveFingerprint)
                savedContent.add(digest.data(), digest.size());
            if (LuaV2::isEntry(source.mKind, LuaV2::Role::Client) || LuaV2::isModule(source.mKind, LuaV2::Role::Client))
                manifest.add(digest.data(), digest.size());
        }
        if (saveFingerprint)
            *saveFingerprint = savedContent.finish();
        // Scenario changes affect live peers. They migrate their own saved pages and
        // do not change the installed content or character prediction contract.
        if (const auto* rules = LuaV2::sessionRules(records))
        {
            for (const auto* source : { &rules->mScenario, &rules->mActorModels, &rules->mInventory })
                manifest.add(source->data(), source->size());
        }
        scripts->mRecords = std::move(records);
        return { manifest.finish(), std::move(scripts) };
    }

    Manifest prepare(const std::vector<std::filesystem::path>& content)
    {
        return prepareSources(content, nullptr, EsmLoader::loadRecords(content));
    }

    ContentFingerprint fingerprint(const std::vector<std::filesystem::path>& content)
    {
        // Digest-only TES3 callers also fingerprint deliberately reordered plugins.
        for (const auto& path : content)
            if (!logicalName(path).ends_with(".nscripts")
                && ESM::readFormat(*Files::openBinaryInputFileStream(path)) == ESM::Format::Tes4)
                return prepare(content).mFingerprint;
        return prepareSources(content, nullptr).mFingerprint;
    }

    void preparePlayerStart(EsmLoader::WorldContent& world, const Manifest& manifest)
    {
        const auto* rules = LuaV2::sessionRules(world.mRecords);
        if (!rules)
            return;
        if (!manifest.mScripts || LuaV2::sessionRules(manifest.mScripts->mRecords) != rules)
            throw std::runtime_error("Player start and scripts use different game rules");

        // Run only the trusted policy. SERVER entries start later, once the graph exists.
        LuaV2::Runtime runtime(LuaV2::Role::Server, manifest.mScripts);
        runtime.withState([&](lua_State* lua) {
            using namespace LuaUtil::Binding;
            rules->pushFunction(lua, "Start");
            pushString(lua, world.mCellName);
            call(lua, 1, 3);
            if (!lua_isnil(lua, -1))
            {
                lua_rawgetfield(lua, -1, "RequireExactContent");
                world.mRequireExactContent = checkBoolean(lua, -1);
                lua_pop(lua, 1);
                lua_rawgetfield(lua, -1, "CheckpointOnShutdown");
                world.mCheckpointOnShutdown = checkBoolean(lua, -1);
                lua_pop(lua, 1);
                lua_rawgetfield(lua, -1, "TransientAttributes");
                const int count = lua_objlen(lua, -1);
                for (int i = 1; i <= count; ++i)
                {
                    lua_rawgeti(lua, -1, i);
                    world.mTransientAttributes.emplace_back(checkString(lua, -1));
                    lua_pop(lua, 1);
                }
                lua_pop(lua, 1);
            }
            lua_pop(lua, 1);
            const std::string player(checkString(lua, -2));
            const std::string marker(checkString(lua, -1));
            const auto* base = world.mRecords->find(player);
            if (!base || !base->mType->isA("ActorRecord"))
                throw std::runtime_error("Invalid player base " + player);
            const auto entry = world.markerTransform(marker);
            if (!entry || !std::ranges::all_of(entry->pos, [](float v) { return std::isfinite(v); })
                || !std::isfinite(entry->rot[2]) || !LuaV2::Movement{ .mPitch = entry->rot[0] }.valid())
                throw std::runtime_error("Missing or invalid start marker " + marker + " in " + world.mCellName);
            world.mPlayerRecord = "record:" + base->mId;
            world.mEntry = entry;
        });
    }

    static void loadServerCollision(const Config& config, EsmLoader::WorldContent& worldData)
    {
        Files::PathContainer directories(config.mData.begin(), config.mData.end());
        if (directories.empty())
        {
            for (const auto& path : config.mContent)
                if (std::ranges::find(directories, path.parent_path()) == directories.end())
                    directories.push_back(path.parent_path());
        }
        Files::Collections files(directories);
        auto archives = config.mArchives;
        if (archives.empty())
        {
            for (auto path : config.mContent)
            {
                const auto name = Files::pathToUnicodeString(path.replace_extension(".bsa").filename());
                if (files.doesExist(name) && std::ranges::find(archives, name) == archives.end())
                    archives.push_back(name);
            }
        }
        struct Assets
        {
            ToUTF8::Utf8Encoder mEncoder{ ToUTF8::WINDOWS_1252 };
            VFS::Manager mVfs;
        };
        auto assets = std::make_shared<Assets>();
        VFS::registerArchives(&assets->mVfs, files, archives, true, {}, &assets->mEncoder.getStatelessEncoder());
        EsmLoader::loadActorBounds(worldData, assets->mVfs);
        worldData.mLoadInteractionMesh = [assets](const auto& body) {
            return EsmLoader::loadInteractionMesh(body, assets->mVfs);
        };
        worldData.mLoadAnimationKeys = [assets](auto path) { return loadAnimationKeys(assets->mVfs, path); };
        worldData.mItemBounds = [assets](auto path) { return EsmLoader::itemBounds(path, assets->mVfs); };
        worldData.mLoadCollision = [assets](auto& cell) { EsmLoader::loadCollision(cell, assets->mVfs); };
    }

    Network::WorldSession loadWorld(const Config& config, const VFS::Manager* vfs, const LoadProgress& progress)
    {
        if (progress)
            progress({ LoadStage::Content });
        ContentFingerprint saveFingerprint;
        auto worldData = std::make_shared<EsmLoader::WorldContent>(EsmLoader::loadWorldContent(config.mContent, config.mCell,
            config.mAdditionalCells, config.mNormaliseRaceSpeed, fileProgress(progress, LoadStage::Cells),
            config.mFallbackCell, fileProgress(progress, LoadStage::Records)));
        auto manifest = prepareSources(config.mContent, &saveFingerprint, worldData->mRecords);
        preparePlayerStart(*worldData, manifest);
        if (!LuaV2::sessionRules(worldData->mRecords))
            worldData->mInventory.mTrainBaseSkills = config.mTrainBaseSkills;
        if (vfs)
        {
            EsmLoader::loadActorBounds(*worldData, *vfs);
            worldData->mLoadAnimationKeys = [vfs](auto path) { return loadAnimationKeys(*vfs, path); };
            worldData->mItemBounds = [vfs](auto path) { return EsmLoader::itemBounds(path, *vfs); };
            worldData->mLoadCollision = [vfs](auto& cell) { EsmLoader::loadCollision(cell, *vfs); };
            worldData->mLoadInteractionMesh = [vfs](const auto& body) {
                return EsmLoader::loadInteractionMesh(body, *vfs);
            };
        }
        else if (worldData->mLand || !worldData->mPlacements.empty() || !worldData->mAdditionalCells.empty())
            loadServerCollision(config, *worldData);
        if (worldData->mLoadInteractionMesh)
            worldData->mLoadInteractionMesh = EsmLoader::cacheInteractionMeshes(std::move(worldData->mLoadInteractionMesh));
        if (progress)
            progress({ LoadStage::Collision });
        if (worldData->mLoadCollision)
        {
            worldData->mLoadCollision(*worldData);
            for (auto& [key, cell] : worldData->mAdditionalCells)
                worldData->mLoadCollision(cell);
        }
        if (worldData->mGeometry.empty() && (!worldData->mPlacements.empty() || !worldData->mDoor.isSet()))
            throw std::runtime_error("No solid collision geometry in the selected cell");
        for (const auto& [key, cell] : worldData->mAdditionalCells)
            if (cell.mGeometry.empty())
                throw std::runtime_error("No solid collision geometry in " + cell.mCellName);
        const DoorState door{ worldData->mDoor.isSet() ? worldData->mDoor.toUint32() : 0 };
        if (progress)
            progress({ LoadStage::World });
        Network::WorldSession world(manifest.mFingerprint, door, {}, std::move(manifest.mScripts),
            saveFingerprint, std::move(worldData));
        world.setExteriorRadius(config.mExteriorRadius);
        return world;
    }
}
