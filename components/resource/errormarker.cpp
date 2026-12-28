#include "errormarker.hpp"

#include <components/files/memorystream.hpp>

#include <resource/markerbytes.hpp>

namespace Resource
{
    Nif::NIFFilePtr readEmbeddedErrorMarker()
    {
        auto file = std::make_shared<Nif::NIFFile>(VFS::Path::NormalizedView("marker_error.nif"));
        Nif::Reader reader(*file, nullptr);
        reader.parse(std::make_unique<Files::IMemStream>(
            reinterpret_cast<const char*>(sErrorMarker), sizeof(sErrorMarker)));
        return file;
    }
}
