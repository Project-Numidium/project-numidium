#include "content.hpp"

#include "scripting/bundle.hpp"

#include <array>
#include <fstream>
#include <limits>
#include <memory>
#include <set>
#include <stdexcept>

#include <boost/program_options.hpp>
#include <openssl/evp.h>

#include <components/esmloader/interiordoor.hpp>
#include <components/files/collections.hpp>
#include <components/files/configfileparser.hpp>
#include <components/files/configurationmanager.hpp>
#include <components/files/conversion.hpp>
#include <components/files/openfile.hpp>
#include <components/misc/pathhelpers.hpp>
#include <components/misc/strings/lower.hpp>

namespace Network::Content
{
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
            "content", bpo::value<std::vector<std::string>>()->composing()->required())(
            "cell", bpo::value<std::string>()->required())("port", bpo::value<unsigned>()->default_value(25565))(
            "world", bpo::value<std::string>());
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
        if (!values["world"].empty())
        {
            config.mWorldId = WorldId::parse(values["world"].as<std::string>());
            if (!config.mWorldId)
                throw std::invalid_argument("Expected a world UUID in the server config");
        }
        config.mCell = values["cell"].as<std::string>();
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

    Manifest prepare(const std::vector<std::filesystem::path>& content)
    {
        auto scripts = std::make_shared<Scripting::Bundle>();
        Sha256 manifest;
        constexpr std::string_view version = "OpenMW-Nox ordered content v1";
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
            if (name.ends_with(".omwscripts"))
            {
                const auto text = Scripting::readSource(path);
                Sha256 hash;
                hash.add(text.data(), text.size());
                const auto digest = hash.finish();
                manifest.add(digest.data(), digest.size());
                Scripting::addDeclarations(*scripts, path, text);
                continue;
            }
            const auto digest = hashFile(path);
            manifest.add(digest.data(), digest.size());
        }
        // The manifest already covers each path and role. Include the resolved source in declaration order.
        // Preserve the original fingerprint for content without multiplayer scripts.
        for (const auto& source : scripts->mSources)
        {
            Sha256 hash;
            hash.add(source.mText.data(), source.mText.size());
            const auto digest = hash.finish();
            manifest.add(digest.data(), digest.size());
        }
        return { manifest.finish(), std::move(scripts) };
    }

    ContentFingerprint fingerprint(const std::vector<std::filesystem::path>& content)
    {
        return prepare(content).mFingerprint;
    }

    Network::WorldSession loadWorld(const Config& config)
    {
        auto manifest = prepare(config.mContent);
        const auto door = EsmLoader::loadInteriorDoor(config.mContent, config.mCell);
        return { manifest.mFingerprint, door.toUint32(), {}, std::move(manifest.mScripts) };
    }
}
