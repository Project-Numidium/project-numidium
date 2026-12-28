#include "colladacollision.hpp"

#include "collisionshape.hpp"

#include <components/asset/collada.hpp>
#include <components/misc/strings/algorithm.hpp>

#include <assimp/scene.h>

#include <limits>
#include <stdexcept>

namespace Resource
{
    namespace
    {
        void collect(const aiScene& scene, const aiNode& node, const aiMatrix4x4& parent,
            Physics::TriangleMesh& visible, Physics::TriangleMesh& authored, bool collision)
        {
            const auto matrix = parent * node.mTransformation;
            collision = collision || Misc::StringUtils::ciEqual(node.mName.C_Str(), "Collision");
            auto& target = collision ? authored : visible;
            for (unsigned i = 0; i < node.mNumMeshes; ++i)
            {
                const auto& mesh = *scene.mMeshes[node.mMeshes[i]];
                if (!(mesh.mPrimitiveTypes & aiPrimitiveType_TRIANGLE))
                    continue;
                if (target.mVertices.size() > std::numeric_limits<std::uint32_t>::max() - mesh.mNumVertices)
                    throw std::runtime_error("Too many Collada collision vertices");
                const auto base = static_cast<std::uint32_t>(target.mVertices.size());
                for (unsigned j = 0; j < mesh.mNumVertices; ++j)
                {
                    const auto position = matrix * mesh.mVertices[j];
                    target.mVertices.emplace_back(position.x, position.y, position.z);
                }
                for (unsigned j = 0; j < mesh.mNumFaces; ++j)
                {
                    const auto& face = mesh.mFaces[j];
                    if (face.mNumIndices == 3)
                        target.mTriangles.push_back(
                            { base + face.mIndices[0], base + face.mIndices[1], base + face.mIndices[2] });
                }
            }
            for (unsigned i = 0; i < node.mNumChildren; ++i)
                collect(scene, *node.mChildren[i], matrix, visible, authored, collision);
        }
    }

    std::shared_ptr<const CollisionShape> loadColladaCollision(VFS::Path::NormalizedView path, std::istream& stream)
    {
        auto source = Asset::readCollada(path.value(), stream);
        Physics::TriangleMesh visible, authored;
        collect(*source.mScene, *source.mScene->mRootNode, {}, visible, authored, false);
        auto& mesh = authored.mTriangles.empty() ? visible : authored;
        if (mesh.mTriangles.empty())
            return {};
        auto low = mesh.mVertices.front();
        auto high = low;
        for (const auto& position : mesh.mVertices)
            for (unsigned i = 0; i < 3; ++i)
            {
                low[i] = std::min(low[i], position[i]);
                high[i] = std::max(high[i], position[i]);
            }
        auto result = std::make_shared<CollisionShape>();
        result->mRoot = std::make_shared<Physics::TriangleMesh>(std::move(mesh));
        result->mCollisionBox.mCenter = (low + high) * .5f;
        result->mCollisionBox.mExtents = (high - low) * .5f;
        result->mFileName = path;
        result->mFileHash = std::move(source.mHash);
        return result;
    }
}
