#ifndef NUMIDIUM_COMPONENTS_ESMLOADER_RECORDCATALOG_H
#define NUMIDIUM_COMPONENTS_ESMLOADER_RECORDCATALOG_H

#include <filesystem>
#include <functional>
#include <memory>
#include <span>

namespace ESM
{
    struct DialInfo;
}

namespace LuaV2
{
    class RecordCatalog;
    struct RecordType;
    struct RecordDefinition;
}

namespace EsmLoader
{
    LuaV2::RecordDefinition describeInfo(const ESM::DialInfo& info);

    // Reuse the definitions already loaded by the native world.
    template <class T>
    void addInventoryRecord(LuaV2::RecordCatalog& catalog, const T& record, const LuaV2::RecordType& type);

    std::shared_ptr<const LuaV2::RecordCatalog> loadRecords(std::span<const std::filesystem::path> files,
        const std::function<void(std::size_t, float)>& progress = {});
}

#endif
