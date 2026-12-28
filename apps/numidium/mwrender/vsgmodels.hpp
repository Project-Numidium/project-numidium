#ifndef NUMIDIUM_MWRENDER_VSGMODELS_HPP
#define NUMIDIUM_MWRENDER_VSGMODELS_HPP

#include <components/esmloader/worldcontent.hpp>

#include <vsg/core/Array.h>
#include <vsg/nodes/Group.h>

namespace Resource
{
    class NifFileManager;
}

namespace VFS
{
    class Manager;
}

namespace MWRender
{
    vsg::ref_ptr<vsg::Group> buildVsgModels(const VFS::Manager& vfs, Resource::NifFileManager& files,
        std::span<const EsmLoader::Placement> placements, std::string_view normalSuffix,
        vsg::ref_ptr<vsg::vec4Array> lights);
}

#endif
