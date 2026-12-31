#include "hierarchy.hpp"

#include <cmath>
#include <cstring>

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

    std::shared_ptr<Mesh> makeActorMesh(const MeshView& view, std::optional<unsigned> uvSet)
    {
        const auto copy = []<class T, size_t N>(std::vector<T>& out, FloatStream<N> stream) {
            static_assert(sizeof(T) == N * sizeof(float) && std::is_trivially_copyable_v<T>);
            out.resize(stream.size());
            if (!out.empty())
                std::memcpy(out.data(), stream.mBytes.data(), out.size() * sizeof(T));
        };
        auto mesh = std::make_shared<Mesh>();
        const auto indices = triangleIndices(view);
        mesh->mIndices.assign(indices.begin(), indices.end());
        copy(mesh->mPositions, view.mPositions);
        copy(mesh->mNormals, view.mNormals);
        copy(mesh->mColors, view.mColors);
        if (uvSet && !view.mTexCoords.empty())
            copy(mesh->mUV, view.mTexCoords[*uvSet < view.mTexCoords.size() ? *uvSet : 0]);
        return mesh;
    }

    TexturePtr packStrandDetail(const Texture* height, const Texture* layer)
    {
        if (!height && !layer)
            return {};
        const auto& source = layer ? *layer : *height;
        const unsigned width = source.mWidth, heightPixels = source.mHeight;
        if (width > 4096 || heightPixels > 4096 || !width || !heightPixels)
            return {};
        auto result = std::make_shared<Texture>();
        result->mName = source.mName;
        result->mWidth = width;
        result->mHeight = heightPixels;
        result->mBottomLeft = source.mBottomLeft;
        auto& pixels = result->mPixels;
        if (layer)
            pixels = unpackRgba(*layer);
        else
            pixels.resize(size_t(width) * heightPixels * 4);
        // R is height. G and A are layer luminance and coverage. The diffuse
        // texture remains the single source of silhouette alpha for every pass.
        if (height && (height->mWidth != width || height->mHeight != heightPixels
                          || height->mBottomLeft != source.mBottomLeft))
            height = nullptr;
        const auto relief = height ? unpackRgba(*height) : std::vector<std::uint8_t>{};
        for (size_t i = 0; i < pixels.size(); i += 4)
            pixels[i] = height ? relief[i] : 128;

        // Build mip levels once when the material enters the scene cache.
        size_t start = 0;
        for (unsigned w = width, h = heightPixels; w > 1 || h > 1; w = std::max(w / 2, 1u), h = std::max(h / 2, 1u))
        {
            const auto next = pixels.size();
            result->mMipOffsets.push_back(static_cast<unsigned>(next));
            for (unsigned y = 0; y < std::max(h / 2, 1u); ++y)
                for (unsigned x = 0; x < std::max(w / 2, 1u); ++x)
                    for (unsigned channel = 0; channel < 4; ++channel)
                    {
                        const auto i = start + (y * w + x) * 8 + channel;
                        const auto dx = w > 1 ? 4u : 0u, dy = h > 1 ? 4 * w : 0;
                        pixels.push_back(static_cast<std::uint8_t>(
                            (pixels[i] + pixels[i + dx] + pixels[i + dy] + pixels[i + dx + dy] + 2) / 4));
                    }
            start = next;
        }
        return result;
    }

    static void rotateNormals(std::span<const unsigned> indices, std::span<const glm::vec3> original,
        std::span<const glm::vec3> positions, std::span<glm::vec3> normals)
    {
        const size_t count = positions.size();
        if (original.size() != count || normals.size() != count)
            return;
        // Keep split seams and artist-authored smoothing. Rebuilding normals from the
        // final geometry alone loses both on thin, curved sheets.
        std::vector<glm::vec3> before(count, glm::vec3(0)), after(count, glm::vec3(0));
        for (size_t i = 2; i < indices.size(); i += 3)
        {
            const auto a = indices[i - 2], b = indices[i - 1], c = indices[i];
            if (std::max({ a, b, c }) >= count)
                continue;
            const auto face = [&](const auto& p) { return glm::cross(p[b] - p[a], p[c] - p[a]); };
            const auto from = face(original), to = face(positions);
            for (auto index : { a, b, c })
            {
                before[index] += from;
                after[index] += to;
            }
        }
        for (size_t i = 0; i < count; ++i)
        {
            const float a = glm::length(before[i]), b = glm::length(after[i]);
            if (!(a > 1e-8f && b > 1e-8f))
                continue;
            const auto from = before[i] / a, to = after[i] / b;
            const float cosine = glm::dot(from, to);
            if (cosine < -.9999f)
                continue;
            const auto axis = glm::cross(from, to);
            auto& n = normals[i];
            const auto delta = glm::cross(axis, n);
            n += delta + glm::cross(axis, delta) / (1.f + cosine);
        }
    }

    void adjustMorphNormals(Mesh& mesh, std::span<const glm::vec3> original)
    {
        rotateNormals(mesh.mIndices, original, mesh.mPositions, mesh.mNormals);
    }

    void Deformation::updateNormals(const Mesh& mesh)
    {
        mNormals = mesh.mNormals;
        rotateNormals(mesh.mIndices, mesh.mPositions, mPositions, mNormals);
    }

    void Surface::inherit(const Surface& child)
    {
        if (child.mColors)
            mColors = child.mColors;
        if (child.mFacing)
            mFacing = child.mFacing;
        if (child.mEnvironment)
        {
            mEnvironment = child.mEnvironment;
            mEnvironmentFrames = child.mEnvironmentFrames;
            mEnvironmentTint = child.mEnvironmentTint;
        }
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
        {
            mBase = child.mBase;
            mBaseFrames = child.mBaseFrames;
        }
        if (child.mStrands)
            mStrands = child.mStrands;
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

    void Deformation::morph(const Mesh& mesh, std::span<const float> weights)
    {
        if (mesh.mMorphs.empty() || mesh.mMorphs.front().size() != mesh.mPositions.size())
            return;
        mPositions = mesh.mMorphs.front();
        for (size_t i = 1; i < std::min(mesh.mMorphs.size(), weights.size()); ++i)
            applyMorph(mPositions, mesh.mMorphs[i], weights[i]);
    }

    static std::vector<MeshHit> intersect(const Hierarchy& scene, const glm::dvec3& from, const glm::dvec3& to,
        bool nearest, const glm::dmat4& initial = glm::dmat4(1.), unsigned mask = ~0u)
    {
        const auto ray = to - from;
        std::vector<MeshHit> hits;
        std::vector<glm::dvec3> points;
        scene.traverse(
            [&](size_t, ScenePath path, const glm::dmat4& world) {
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
                    mesh.mSkin->deform(streams->mPose, [&](auto vertex, const glm::mat4& skin) {
                        points.at(vertex) = glm::vec3(skin * glm::vec4(positions.at(vertex), 1.f));
                    });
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
            },
            false, initial, mask);
        return hits;
    }

    std::optional<MeshHit> pick(
        const Hierarchy& scene, const glm::dvec3& from, const glm::dvec3& to, const glm::dmat4& initial, unsigned mask)
    {
        auto hits = intersect(scene, from, to, true, initial, mask);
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
