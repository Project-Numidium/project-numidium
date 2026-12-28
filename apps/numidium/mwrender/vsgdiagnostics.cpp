#include "vsgdiagnostics.hpp"

#include <osg/Geometry>
#include <osg/Transform>

#include <vsg/core/Value.h>
#include <vsg/io/write.h>
#include <vsg/nodes/MatrixTransform.h>

#include <stdexcept>
#include <unordered_map>

namespace MWRender
{
    namespace
    {
        // Retain instancing in the dump and avoid expanding each shared subtree per placement.
        struct Snapshot
        {
            osg::NodeVisitor mVisitor;
            std::unordered_map<const osg::Node*, vsg::ref_ptr<vsg::Group>> mNodes;

            vsg::ref_ptr<vsg::Group> visit(const osg::Node& node)
            {
                if (const auto it = mNodes.find(&node); it != mNodes.end())
                    return it->second;

                vsg::ref_ptr<vsg::Group> result;
                if (const auto* transform = node.asTransform())
                {
                    osg::Matrix matrix;
                    transform->computeLocalToWorldMatrix(matrix, &mVisitor);
                    vsg::dmat4 local;
                    for (int i = 0; i < 4; ++i)
                        for (int j = 0; j < 4; ++j)
                            local[i][j] = matrix(i, j);
                    result = vsg::MatrixTransform::create(local);
                }
                else
                    result = vsg::Group::create();

                mNodes.emplace(&node, result);
                result->setValue("name", node.getName());
                result->setValue("type", node.className());
                result->setValue("mask", node.getNodeMask());
                if (const auto* state = node.getStateSet())
                {
                    result->setValue("renderBin", state->getBinNumber());
                    result->setValue("renderBinName", state->getBinName());
                }
                if (const auto* callback = node.getUpdateCallback())
                    result->setValue("update", callback->className());
                if (const auto* geometry = dynamic_cast<const osg::Geometry*>(&node))
                {
                    result->setValue("primitiveSets", geometry->getNumPrimitiveSets());
                    if (const auto* vertices = geometry->getVertexArray())
                        result->setValue("vertices", vertices->getNumElements());
                }
                if (const auto* group = node.asGroup())
                    for (unsigned i = 0; i < group->getNumChildren(); ++i)
                        result->addChild(visit(*group->getChild(i)));
                return result;
            }
        };
    }

    void writeVsgHierarchy(const osg::Node& root, const std::filesystem::path& filename)
    {
        if (!vsg::write(Snapshot{}.visit(root), vsg::Path(filename.native())))
            throw std::runtime_error("Failed to write VSG scene hierarchy");
    }
}
