#ifndef NUMIDIUM_COMPONENTS_LUAV2_BUNDLE_H
#define NUMIDIUM_COMPONENTS_LUAV2_BUNDLE_H

#include "script.hpp"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace VFS
{
    class Manager;
}

namespace LuaV2
{
    class RecordCatalog;

    struct Source
    {
        ScriptKind mKind;
        std::string mPath;
        std::string mText;
        std::string mPackage;
    };

    // Sources are resolved once, before either VM starts.
    struct Bundle
    {
        std::vector<std::string> mContentNames;
        std::vector<Source> mSources;
        std::shared_ptr<const RecordCatalog> mRecords;

        bool hasEntry(Role role) const;
    };

    enum class SourceSet
    {
        All,
        ClientOnly
    };

    std::string readSource(const std::filesystem::path& path);
    void addDeclarations(Bundle& bundle, const std::filesystem::path& manifest, std::string_view text,
        SourceSet sources = SourceSet::All);
    void addDeclarations(Bundle& bundle, const VFS::Manager& vfs, std::string_view manifest, std::string_view text,
        SourceSet sources = SourceSet::All);
}

#endif
