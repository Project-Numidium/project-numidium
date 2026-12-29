#ifndef NUMIDIUM_MWRENDER_VSGDIAGNOSTICS_HPP
#define NUMIDIUM_MWRENDER_VSGDIAGNOSTICS_HPP

#include <filesystem>

namespace Render
{
    struct HierarchySnapshot;
}

namespace MWRender
{
    // showscenegraph dumps the logical hierarchy, without vertex or texture payloads.
    void writeVsgHierarchy(const Render::HierarchySnapshot& snapshot, const std::filesystem::path& filename);
}

#endif
