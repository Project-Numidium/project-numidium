#ifndef NUMIDIUM_MWRENDER_VSGDIAGNOSTICS_HPP
#define NUMIDIUM_MWRENDER_VSGDIAGNOSTICS_HPP

#include <filesystem>

namespace osg
{
    class Node;
}

namespace MWRender
{
    // showscenegraph dumps the logical hierarchy, without vertex or texture payloads.
    void writeVsgHierarchy(const osg::Node& root, const std::filesystem::path& filename);
}

#endif
