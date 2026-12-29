#include "hierarchy.hpp"

#include <cmath>

namespace Render
{
    std::vector<std::uint16_t> triangleIndices(const MeshView& mesh)
    {
        std::vector<uint16_t> indices;
        for (const auto& primitive : mesh.mPrimitives)
        {
            if (primitive.mTopology == Render::Topology::Lines)
                continue;
            const auto src = primitive.mIndices;
            const bool strip = primitive.mTopology == Render::Topology::TriangleStrip;
            for (size_t i = 2; i < src.size(); i += strip ? 1 : 3)
            {
                auto a = src[i - 2], b = src[i - 1], c = src[i];
                if (a == b || b == c || a == c || std::max({ a, b, c }) >= mesh.mPositions.size())
                    continue;
                if (strip && i % 2)
                    std::swap(a, b);
                indices.insert(indices.end(), { a, b, c });
            }
        }
        return indices;
    }

    void Surface::inherit(const Surface& child)
    {
        if (child.mColors)
            mColors = child.mColors;
        if (child.mUV)
            mUV = child.mUV;
        if (child.mTest)
            mTest = child.mTest;
        if (child.mCutoff)
            mCutoff = child.mCutoff;
        if (child.mBlend)
            mBlend = child.mBlend;
        if (child.mAdditive)
            mAdditive = child.mAdditive;
        if (child.mBase)
            mBase = child.mBase;
        if (child.mNormal)
            mNormal = child.mNormal;
        if (child.mGlow)
            mGlow = child.mGlow;
    }

    Surface resolveSurface(ScenePath path)
    {
        Surface result;
        for (const auto* node : path)
            if (node->mSurface)
                result.inherit(*node->mSurface);
        return result;
    }

    void Deformation::morph(std::span<const float> weights)
    {
        if (mMorphs.empty() || mMorphs.front().size() != mPositions.size())
            return;
        mPositions = mMorphs.front();
        for (size_t i = 1; i < std::min(mMorphs.size(), weights.size()); ++i)
            applyMorph(mPositions, mMorphs[i], weights[i]);
    }

    static std::vector<MeshHit> intersect(
        const Hierarchy& scene, const glm::dvec3& from, const glm::dvec3& to, bool nearest)
    {
        const auto ray = to - from;
        std::vector<MeshHit> hits;
        std::vector<glm::dvec3> points;
        scene.traverse([&](size_t, ScenePath path, const glm::dmat4& world) {
            const auto& node = *path.back();
            if (!node.mMesh)
                return;
            const auto& mesh = *node.mMesh;
            const auto& streams = node.mDeformation;
            const auto& positions = streams && !streams->mPositions.empty() ? streams->mPositions : mesh.mPositions;
            points.assign(positions.begin(), positions.end());
            if (mesh.mSkin && streams)
            {
                // Match the shader's weighted matrices, including vertices without any influences.
                for (const auto& [weights, vertices] : mesh.mSkin->mInfluences)
                {
                    glm::mat4 skin(0.f);
                    for (auto [joint, weight] : weights)
                        skin += streams->mPose.at(joint) * weight;
                    for (auto vertex : vertices)
                        points.at(vertex) = glm::vec3(skin * glm::vec4(positions.at(vertex), 1.f));
                }
            }
            for (auto& point : points)
                point = glm::dvec3(world * glm::dvec4(point, 1.));
            for (size_t i = 2; i < mesh.mIndices.size(); i += 3)
            {
                const auto& a = points.at(mesh.mIndices[i - 2]);
                const auto ab = points.at(mesh.mIndices[i - 1]) - a;
                const auto ac = points.at(mesh.mIndices[i]) - a;
                const auto p = glm::cross(ray, ac);
                const auto det = glm::dot(ab, p);
                if (std::abs(det) < 1e-12)
                    continue;
                const auto offset = from - a;
                const auto u = glm::dot(offset, p) / det;
                if (u < 0 || u > 1)
                    continue;
                const auto q = glm::cross(offset, ab);
                const auto v = glm::dot(ray, q) / det;
                if (v < 0 || u + v > 1)
                    continue;
                const auto fraction = glm::dot(ac, q) / det;
                if (!(fraction >= 0 && fraction <= 1))
                    continue;
                if (nearest && !hits.empty())
                {
                    if (fraction >= hits.front().mFraction)
                        continue;
                    hits.clear();
                }
                auto& result = hits.emplace_back();
                result.mFirstVertex = mesh.mIndices[i - 2];
                result.mPosition = from + fraction * ray;
                result.mNormal = glm::normalize(glm::cross(ab, ac));
                result.mFraction = fraction;
                for (const auto* step : path)
                    result.mPath.push_back(static_cast<size_t>(step - scene.mNodes.data()));
            }
        });
        return hits;
    }

    std::optional<MeshHit> pick(const Hierarchy& scene, const glm::dvec3& from, const glm::dvec3& to)
    {
        auto hits = intersect(scene, from, to, true);
        if (hits.empty())
            return std::nullopt;
        return std::move(hits.front());
    }

    std::vector<MeshHit> intersections(const Hierarchy& scene, const glm::dvec3& from, const glm::dvec3& to)
    {
        auto hits = intersect(scene, from, to, false);
        std::stable_sort(hits.begin(), hits.end(), [](const MeshHit& a, const MeshHit& b) {
            return a.mFraction < b.mFraction;
        });
        return hits;
    }
}
