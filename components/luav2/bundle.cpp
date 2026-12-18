#include "bundle.hpp"

#include <components/files/conversion.hpp>
#include <components/files/openfile.hpp>
#include <components/misc/strings/algorithm.hpp>
#include <components/vfs/manager.hpp>

#include <algorithm>
#include <fstream>
#include <sstream>

namespace LuaV2
{
    namespace
    {
        constexpr std::size_t maxSourceSize = 4 * 1024 * 1024;
        constexpr std::size_t maxBundleSize = 16 * 1024 * 1024;
        constexpr std::size_t maxSources = 256;

        void validatePath(const std::string& path)
        {
            if (path.empty() || path.size() > 512 || path.find_first_of("\\:") != std::string::npos
                || path.find('\0') != std::string::npos || path.find("//") != std::string::npos)
                throw std::invalid_argument("Invalid Luau script path: " + path);

            const auto relative = Files::pathFromUnicodeString(path);
            if (relative.has_root_path() || std::ranges::find(relative, "..") != relative.end()
                || std::ranges::find(relative, ".") != relative.end())
                throw std::invalid_argument("Expected a relative Luau script path: " + path);
        }

        std::filesystem::path resolve(const std::filesystem::path& manifest, const std::string& path)
        {
            const auto root = std::filesystem::canonical(std::filesystem::absolute(manifest).parent_path());
            const auto file = std::filesystem::canonical(root / Files::pathFromUnicodeString(path));
            const auto local = file.lexically_relative(root);
            if (local.empty() || *local.begin() == ".." || !std::filesystem::is_regular_file(file))
                throw std::invalid_argument("Luau script outside content directory: " + path);
            return file;
        }
    }

    std::string readSource(const std::filesystem::path& path)
    {
        const auto size = std::filesystem::file_size(path);
        if (size > maxSourceSize)
            throw std::runtime_error("Luau script or manifest too large: " + Files::pathToUnicodeString(path));

        auto stream = Files::openBinaryInputFileStream(path);
        std::string text(static_cast<std::size_t>(size), '\0');
        if (!stream->read(text.data(), static_cast<std::streamsize>(size)) || stream->peek() != EOF)
            throw std::runtime_error("Could not read Luau source: " + Files::pathToUnicodeString(path));
        return text;
    }

    bool Bundle::hasEntry(Role role) const
    {
        return std::ranges::any_of(mSources, [role](const Source& source) { return isEntry(source.mKind, role); });
    }

    namespace
    {
        template <class Read>
        void parseManifest(
            Bundle& bundle, std::string_view package, std::string_view text, SourceSet sources, Read read)
        {
            if (text.size() > maxSourceSize)
                throw std::runtime_error("Luau manifest too large");

            std::size_t total = 0;
            for (const auto& source : bundle.mSources)
                total += source.mText.size();

            std::istringstream lines{ std::string(text) };
            for (std::string line; std::getline(lines, line);)
            {
                Misc::StringUtils::trim(line);
                if (line.empty() || line.front() == '#')
                    continue;

                const auto colon = line.find(':');
                if (colon == std::string::npos)
                    throw std::invalid_argument("Missing script path in " + line);

                auto path = line.substr(colon + 1);
                Misc::StringUtils::trim(path);
                const auto kind = parseScriptKind(std::string_view(line).substr(0, colon), path);
                if (!kind)
                    continue;

                validatePath(path);
                if (sources == SourceSet::ClientOnly && !isEntry(*kind, Role::Client) && !isModule(*kind, Role::Client))
                    continue;

                if (bundle.mSources.size() >= maxSources)
                    throw std::runtime_error("Too many Luau scripts");
                if (std::ranges::any_of(bundle.mSources,
                        [&](const Source& source) { return Misc::StringUtils::ciEqual(source.mPath, path); }))
                    throw std::runtime_error("Duplicate Luau script: " + path);

                auto source = read(path);
                total += source.size();
                if (total > maxBundleSize)
                    throw std::runtime_error("Luau script bundle exceeds size limit");
                bundle.mSources.push_back({ *kind, std::move(path), std::move(source), std::string(package) });
            }
        }
    }

    void addDeclarations(
        Bundle& bundle, const std::filesystem::path& manifest, std::string_view text, SourceSet sources)
    {
        parseManifest(bundle, Files::pathToUnicodeString(manifest.filename()), text, sources,
            [&](const std::string& path) { return readSource(resolve(manifest, path)); });
    }

    void addDeclarations(
        Bundle& bundle, const VFS::Manager& vfs, std::string_view manifest, std::string_view text, SourceSet sources)
    {
        parseManifest(bundle, manifest, text, sources, [&](const std::string& path) {
            auto stream = vfs.get(VFS::Path::Normalized(path));
            std::string source;
            char buffer[8192];
            while (stream->read(buffer, sizeof(buffer)) || stream->gcount() > 0)
            {
                source.append(buffer, static_cast<std::size_t>(stream->gcount()));
                if (source.size() > maxSourceSize)
                    throw std::runtime_error("Luau script too large: " + path);
            }
            if (!stream->eof() || stream->bad())
                throw std::runtime_error("Could not read Luau source: " + path);
            return source;
        });
    }
}
