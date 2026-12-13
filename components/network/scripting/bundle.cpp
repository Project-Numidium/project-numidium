#include "bundle.hpp"

#include <components/files/conversion.hpp>
#include <components/files/openfile.hpp>
#include <components/misc/strings/algorithm.hpp>

#include <algorithm>
#include <fstream>
#include <sstream>

namespace Network::Scripting
{
    namespace
    {
        constexpr std::size_t maxSourceSize = 4 * 1024 * 1024;
        constexpr std::size_t maxBundleSize = 16 * 1024 * 1024;
        constexpr std::size_t maxSources = 256;

        std::filesystem::path resolve(const std::filesystem::path& manifest, const std::string& path)
        {
            if (path.empty() || path.size() > 512 || path.find_first_of("\\:") != std::string::npos
                || path.find('\0') != std::string::npos || path.find("//") != std::string::npos)
                throw std::invalid_argument("Invalid multiplayer script path: " + path);

            const auto relative = Files::pathFromUnicodeString(path);
            if (relative.has_root_path() || std::ranges::find(relative, "..") != relative.end()
                || std::ranges::find(relative, ".") != relative.end())
                throw std::invalid_argument("Expected a relative multiplayer script path: " + path);

            const auto root = std::filesystem::canonical(std::filesystem::absolute(manifest).parent_path());
            const auto file = std::filesystem::canonical(root / relative);
            const auto local = file.lexically_relative(root);
            if (local.empty() || *local.begin() == ".." || !std::filesystem::is_regular_file(file))
                throw std::invalid_argument("Multiplayer script outside content directory: " + path);
            return file;
        }
    }

    std::string readSource(const std::filesystem::path& path)
    {
        const auto size = std::filesystem::file_size(path);
        if (size > maxSourceSize)
            throw std::runtime_error("Multiplayer script or manifest too large: " + Files::pathToUnicodeString(path));

        auto stream = Files::openBinaryInputFileStream(path);
        std::string text(static_cast<std::size_t>(size), '\0');
        if (!stream->read(text.data(), static_cast<std::streamsize>(size)) || stream->peek() != EOF)
            throw std::runtime_error("Could not read multiplayer source: " + Files::pathToUnicodeString(path));
        return text;
    }

    void addDeclarations(Bundle& bundle, const std::filesystem::path& manifest, std::string_view text)
    {
        std::size_t total = 0;
        for (const auto& source : bundle.mSources)
            total += source.mText.size();

        std::istringstream lines{ std::string(text) };
        for (std::string line; std::getline(lines, line);)
        {
            Misc::StringUtils::trim(line);
            const auto colon = line.find(':');
            if (line.empty() || line.front() == '#' || colon == std::string::npos)
                continue;
            auto path = line.substr(colon + 1);
            Misc::StringUtils::trim(path);
            const auto role = LuaUtil::multiplayerScript(std::string_view(line).substr(0, colon), path);
            if (!role)
                continue;

            if (bundle.mSources.size() >= maxSources)
                throw std::runtime_error("Too many multiplayer scripts");
            if (std::ranges::any_of(
                    bundle.mSources, [&](const Source& s) { return Misc::StringUtils::ciEqual(s.mPath, path); }))
                throw std::runtime_error("Duplicate multiplayer script: " + path);

            auto source = readSource(resolve(manifest, path));
            total += source.size();
            if (total > maxBundleSize)
                throw std::runtime_error("Multiplayer script bundle exceeds size limit");
            bundle.mSources.push_back({ *role, std::move(path), std::move(source) });
        }
    }
}
