#include "collisionshapemanager.hpp"

#include "niffilemanager.hpp"
#include "cachestats.hpp"

#include <components/misc/osguservalues.hpp>
#include <components/misc/pathhelpers.hpp>
#include <components/nif/collisionloader.hpp>
#include <components/sceneutil/visitor.hpp>

#include <osg/Drawable>
#include <osg/Transform>
#include <osg/TriangleFunctor>

#include <limits>
#include <stdexcept>

namespace Resource
{
    namespace
    {
        struct CollectTriangles
        {
            Physics::TriangleMesh* mMesh = nullptr;
            osg::Matrixf mMatrix;

            void operator()(const osg::Vec3& a, const osg::Vec3& b, const osg::Vec3& c, bool = false)
            {
                auto& vertices = mMesh->mVertices;
                if (vertices.size() > std::numeric_limits<std::uint32_t>::max() - 3)
                    throw std::length_error("Too many scene collision vertices");
                const auto i = static_cast<std::uint32_t>(vertices.size());
                vertices.insert(vertices.end(), { mMatrix.preMult(a), mMatrix.preMult(b), mMatrix.preMult(c) });
                mMesh->mTriangles.push_back({ i, i + 1, i + 2 });
            }
        };

        struct MeshVisitor final : osg::NodeVisitor
        {
            std::shared_ptr<Physics::TriangleMesh> mMesh = std::make_shared<Physics::TriangleMesh>();

            MeshVisitor()
                : osg::NodeVisitor(TRAVERSE_ALL_CHILDREN)
            {
            }

            void apply(osg::Drawable& drawable) override
            {
                osg::TriangleFunctor<CollectTriangles> functor;
                functor.mMesh = mMesh.get();
                functor.mMatrix = osg::computeLocalToWorld(getNodePath());
                drawable.accept(functor);
            }
        };
    }

    std::shared_ptr<const CollisionShape> loadSceneCollision(osg::Node& node, VFS::Path::NormalizedView name)
    {
        // Named collision subtrees can be hidden. The visible fallback uses ordinary traversal masks.
        SceneUtil::FindByNameVisitor finder("Collision");
        finder.setTraversalMask(~0u);
        finder.setNodeMaskOverride(~0u);
        node.accept(finder);
        std::shared_ptr<Physics::TriangleMesh> mesh;
        if (finder.mFoundNode)
        {
            MeshVisitor selected;
            selected.setTraversalMask(~0u);
            selected.setNodeMaskOverride(~0u);
            finder.mFoundNode->accept(selected);
            mesh = std::move(selected.mMesh);
        }
        if (!mesh || mesh->mTriangles.empty())
        {
            MeshVisitor fallback;
            node.accept(fallback);
            mesh = std::move(fallback.mMesh);
            if (mesh->mTriangles.empty())
                return {};
        }

        osg::BoundingBoxd bounds;
        for (const auto& vertex : mesh->mVertices)
            bounds.expandBy(osg::Vec3d(vertex));
        auto result = std::make_shared<CollisionShape>();
        result->mRoot = std::move(mesh);
        result->mCollisionBox.mCenter = bounds.center();
        result->mCollisionBox.mExtents = (bounds.corner(7) - bounds.corner(0)) * 0.5;
        result->mFileName = name;
        node.getUserValue(Misc::OsgUserValues::sFileHash, result->mFileHash);
        return result;
    }

    CollisionShapeManager::CollisionShapeManager(const VFS::Manager* vfs, NifFileManager& files, double expiryDelay,
        SceneLoader sceneLoader)
        : ResourceManager(vfs, expiryDelay)
        , mFiles(files)
        , mSceneLoader(std::move(sceneLoader))
    {
    }

    std::shared_ptr<const CollisionShape> CollisionShapeManager::getShape(VFS::Path::NormalizedView name)
    {
        if (auto cached = mCache->getRefFromObjectCache(name))
            return cached;
        const auto ext = Misc::getFileExtension(name.value());
        if (mSceneLoader && ext == "spt")
            return {};
        auto source = mSceneLoader && ext != "nif" ? mSceneLoader(name) : Nif::CollisionLoader().load(*mFiles.get(name));
        if (!source)
            return {};
        mCache->addEntryToObjectCache(name.value(), source);
        return source;
    }

    void CollisionShapeManager::reportStats(unsigned int frameNumber, osg::Stats* stats) const
    {
        Resource::reportStats("Collision geometry", frameNumber, mCache->getStats(), *stats);
    }
}
