#ifndef NUMIDIUM_COMPONENTS_RENDER_HIERARCHY_HPP
#define NUMIDIUM_COMPONENTS_RENDER_HIERARCHY_HPP

#include "actor.hpp"
#include "particles.hpp"
#include "rig.hpp"
#include "scene.hpp"
#include "texture.hpp"

#include <glm/mat4x4.hpp>

#include <algorithm>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <vector>

namespace Render
{
    struct Bounds
    {
        glm::dvec3 mCenter{};
        double mRadius = -1;
    };

    // Optional fibre shading for an attachment. Auxiliary maps replace glow and ORM.
    struct StrandMaterial
    {
        TexturePtr mLookup, mDetail;
        float mTransmission = 0, mHighlight = 0, mWrap = 0, mLayerStrength = 0;
    };

    TexturePtr packStrandDetail(const Texture* height, const Texture* layer);

    // A node supplies only the attributes it overrides. Descendants inherit the rest.
    struct Surface
    {
        struct Colors
        {
            glm::vec4 mDiffuse{ 1.f }, mAmbient{ 1.f }, mEmission{}, mSpecular{};
            unsigned mVertexMode = 0;
            bool mDynamic = false;
        };

        std::optional<Colors> mColors;
        std::optional<glm::mat4> mUV;
        std::optional<unsigned> mTest;
        std::optional<float> mCutoff;
        std::optional<bool> mBlend, mAdditive;
        TextureFrames mBaseFrames, mEnvironmentFrames;
        unsigned mFacing = 0;
        TexturePtr mEnvironment;
        glm::vec3 mEnvironmentTint{ 1.f };
        std::shared_ptr<const StrandMaterial> mStrands;
        TexturePtr mBase, mNormal, mGlow;

        void inherit(const Surface& child);
        bool animated() const
        {
            return mBaseFrames || mEnvironmentFrames || mBlend.value_or(false) || mUV || (mColors && mColors->mDynamic);
        }
    };

    std::vector<std::uint16_t> triangleIndices(const MeshView& mesh);
    struct Mesh
    {
        std::vector<glm::vec3> mPositions, mNormals;
        std::vector<glm::vec4> mColors;
        std::vector<glm::vec2> mUV;
        std::vector<unsigned> mIndices;
        std::vector<glm::vec4> mOrigins;
        std::vector<glm::vec3> mAxes;
        std::optional<Skin> mSkin;
        std::vector<std::vector<glm::vec3>> mMorphs;
        Bounds mBounds;
    };

    // Rotate authored normals with the local bend of a morphed triangle mesh.
    void adjustMorphNormals(Mesh& mesh, std::span<const glm::vec3> original);

    // Own the borrowed asset streams, selecting the diffuse UV set for the actor pipeline.
    std::shared_ptr<Mesh> makeActorMesh(const MeshView& view, std::optional<unsigned> uvSet);

    struct Deformation
    {
        std::vector<glm::mat4> mPose;
        std::vector<glm::vec3> mPositions, mNormals;
        void updateNormals(const Mesh& mesh);
        void morph(const Mesh& mesh, std::span<const float> weights);
    };

    struct PointLight
    {
        glm::vec4 mColor;
        float mRadius;
    };

    struct MorphState;
    struct SceneNode
    {
        struct Edge
        {
            size_t mIndex;
            bool mEnabled = true;
        };

        // Stable across reordering and rebuilding the compact node table.
        std::uint64_t mId = 0;
        SceneIndex mAttachment;
        unsigned mMask = ~0u;
        std::vector<Edge> mChildren;
        std::optional<glm::dmat4> mLocal;
        bool mAbsolute = false;
        Bounds mBounds;
        std::unique_ptr<Surface> mSurface;
        std::optional<PointLight> mLight;
        std::shared_ptr<const Mesh> mMesh;
        std::unique_ptr<Deformation> mDeformation;
        std::shared_ptr<const MorphState> mEdit;
        std::unique_ptr<std::vector<Particle>> mParticles;
    };

    struct NodeInfo
    {
        std::string mName, mType, mUpdate, mBinName;
        std::optional<int> mBin;
        std::optional<unsigned> mPrimitives, mVertices;
    };

    using ScenePath = std::span<const SceneNode* const>;
    Surface resolveSurface(ScenePath path);

    // A DAG can share a mesh, transform or subtree. World state belongs to a path, never to a shared node.
    struct Hierarchy
    {
        std::vector<SceneNode> mNodes;
        std::vector<size_t> mRoots;
        unsigned mMask = ~0u;

        template <class Visitor>
        void traverse(Visitor&& visit, bool allChildren = false, const glm::dmat4& initial = glm::dmat4(1.),
            unsigned mask = ~0u) const
        {
            struct Step
            {
                size_t mNext;
                glm::dmat4 mWorld;
            };
            std::vector<Step> stack;
            std::vector<const SceneNode*> path;
            path.reserve(32);
            stack.reserve(32);
            const auto enter = [&](size_t index) {
                const auto& node = mNodes.at(index);
                if (!(mask & mMask & node.mMask))
                    return;
                if (std::find(path.begin(), path.end(), &node) != path.end())
                    throw std::runtime_error("Cycle in scene hierarchy");
                path.push_back(&node);
                const auto parent = stack.empty() ? initial : stack.back().mWorld;
                const auto world = !node.mLocal ? parent : node.mAbsolute ? *node.mLocal : parent * *node.mLocal;
                stack.push_back({ 0, world });
                visit(index, ScenePath(path), world);
            };
            for (auto root : mRoots)
            {
                enter(root);
                while (!path.empty())
                {
                    const auto& children = path.back()->mChildren;
                    auto& next = stack.back().mNext;
                    if (next == children.size())
                    {
                        path.pop_back();
                        stack.pop_back();
                        continue;
                    }
                    const auto edge = children[next++];
                    if (edge.mEnabled || allChildren)
                        enter(edge.mIndex);
                }
            }
        }
    };

    // Shared CPU query geometry for immutable placements. The VSG draw cache owns the GPU streams.
    struct StaticModel
    {
        mutable unsigned mLastVisible = 0;
        Hierarchy mScene;
        std::vector<std::string> mNames;
        glm::dvec3 mMin{}, mMax{};
    };

    struct MeshHit
    {
        std::vector<size_t> mPath;
        glm::dvec3 mPosition, mNormal;
        double mFraction;
        unsigned mFirstVertex;
    };

    // Intersect a finite world-space segment with the active, deformed triangles of a model.
    std::optional<MeshHit> pick(const Hierarchy& scene, const glm::dvec3& from, const glm::dvec3& to,
        const glm::dmat4& initial = glm::dmat4(1.), unsigned mask = ~0u);

    // Ordered hits allow callers to resolve merged meshes and skip filtered objects.
    std::vector<MeshHit> intersections(const Hierarchy& scene, const glm::dvec3& from, const glm::dvec3& to);

    struct HierarchySnapshot
    {
        Hierarchy mScene;
        std::vector<NodeInfo> mInfo;
    };
}

#endif
