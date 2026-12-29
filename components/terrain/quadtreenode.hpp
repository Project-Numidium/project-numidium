#ifndef NUMIDIUM_COMPONENTS_TERRAIN_QUADTREENODE_H
#define NUMIDIUM_COMPONENTS_TERRAIN_QUADTREENODE_H

#include <memory>
#include <osg/BoundingBox>
#include <osg/Vec2f>
#include <vector>

#include "defs.hpp"

namespace Terrain
{

    enum ChildDirection
    {
        NW = 0,
        NE = 1,
        SW = 2,
        SE = 3,
        Root
    };

    class QuadTreeNode;
    class LodCallback
    {
    public:
        virtual ~LodCallback() {}

        enum ReturnValue
        {
            Deeper,
            StopTraversal,
            StopTraversalAndUse
        };
        virtual ReturnValue isSufficientDetail(QuadTreeNode* node, float dist) = 0;
    };

    class ViewData;

    float distance(const osg::BoundingBox&, const osg::Vec3f& v);

    class QuadTreeNode
    {
    public:
        QuadTreeNode(QuadTreeNode* parent, ChildDirection dir, float size, const osg::Vec2f& center);
        ~QuadTreeNode();

        inline QuadTreeNode* getParent() { return mParent; }
        QuadTreeNode* getChild(unsigned int i) { return mChildren[i].get(); }
        unsigned int getNumChildren() const { return static_cast<unsigned>(mChildren.size()); }
        void addChildNode(std::unique_ptr<QuadTreeNode> child)
        {
            mChildren.reserve(4);
            mChildren.push_back(std::move(child));
        }
        void clearChildren() { mChildren.clear(); }

        float distance(const osg::Vec3f& v) const;

        /// Returns our direction relative to the parent node, or Root if we are the root node.
        ChildDirection getDirection() { return mDirection; }

        /// Get neighbour node in this direction
        QuadTreeNode* getNeighbour(Direction dir);

        /// Initialize neighbours - do this after the quadtree is built
        void initNeighbours();

        void setBoundingBox(const osg::BoundingBox& boundingBox);
        const osg::BoundingBox& getBoundingBox() const;
        bool hasValidBounds() const { return mValidBounds; }

        /// size in cell coordinates
        float getSize() const;

        /// center in cell coordinates
        const osg::Vec2f& getCenter() const;

        /// Traverse nodes according to LOD selection.
        void traverseNodes(ViewData* vd, const osg::Vec3f& viewPoint, LodCallback* lodCallback);

    private:
        std::vector<std::unique_ptr<QuadTreeNode>> mChildren;
        QuadTreeNode* mParent;

        QuadTreeNode* mNeighbours[4];

        ChildDirection mDirection;

        osg::BoundingBox mBoundingBox;
        bool mValidBounds;
        float mSize;
        osg::Vec2f mCenter;
    };

}

#endif
