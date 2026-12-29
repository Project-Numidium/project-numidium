#include "vsgdiagnostics.hpp"

#include <components/render/hierarchy.hpp>

#include <vsg/core/Value.h>
#include <vsg/io/write.h>
#include <vsg/nodes/MatrixTransform.h>

#include <stdexcept>

namespace MWRender
{
    void writeVsgHierarchy(const Render::HierarchySnapshot& snapshot, const std::filesystem::path& filename)
    {
        const auto& scene = snapshot.mScene;
        std::vector<vsg::ref_ptr<vsg::Group>> nodes;
        nodes.reserve(scene.mNodes.size());
        for (const auto& node : scene.mNodes)
        {
            const auto& info = snapshot.mInfo.at(nodes.size());
            auto& result = nodes.emplace_back();
            if (node.mLocal)
            {
                vsg::dmat4 local;
                for (unsigned i = 0; i < 4; ++i)
                    for (unsigned j = 0; j < 4; ++j)
                        local[i][j] = (*node.mLocal)[i][j];
                result = vsg::MatrixTransform::create(local);
            }
            else
                result = vsg::Group::create();
            result->setValue("name", info.mName);
            result->setValue("type", info.mType);
            result->setValue("mask", node.mMask);
            if (info.mBin)
            {
                result->setValue("renderBin", *info.mBin);
                result->setValue("renderBinName", info.mBinName);
            }
            if (!info.mUpdate.empty())
                result->setValue("update", info.mUpdate);
            if (info.mPrimitives)
                result->setValue("primitiveSets", *info.mPrimitives);
            if (info.mVertices)
                result->setValue("vertices", *info.mVertices);
        }
        for (size_t i = 0; i < nodes.size(); ++i)
            for (auto edge : scene.mNodes[i].mChildren)
                nodes[i]->addChild(nodes.at(edge.mIndex));
        if (scene.mRoots.size() != 1 || !vsg::write(nodes.at(scene.mRoots.front()), vsg::Path(filename.native())))
            throw std::runtime_error("Failed to write VSG scene hierarchy");
    }
}
