#include "detourdebugdraw.hpp"
#include <components/misc/vector.hpp>

#include <algorithm>

namespace SceneUtil
{
    DebugDraw::DebugDraw(Render::DebugGeometry& group, const Misc::Vec3f& shift, float recastInvertedScaleFactor)
        : mGroup(group)
        , mShift(shift)
        , mRecastInvertedScaleFactor(recastInvertedScaleFactor)
    {
    }

    void DebugDraw::depthMask(bool) {}
    void DebugDraw::texture(bool) {}

    void DebugDraw::beginStrip()
    {
        begin(DU_DRAW_LINES, 1.f);
        mStrip = true;
    }

    void DebugDraw::begin(duDebugDrawPrimitives prim, float size)
    {
        mMode = prim;
        mSize = size;
        mStrip = false;
        mVertices.clear();
    }

    void DebugDraw::vertex(const float* pos, unsigned color)
    {
        vertex(pos[0], pos[1], pos[2], color);
    }

    void DebugDraw::vertex(float x, float y, float z, unsigned color)
    {
        const auto point = Misc::Vec3f(x, z, y) * mRecastInvertedScaleFactor + mShift;
        const glm::vec4 rgba(color & 255, (color >> 8) & 255, (color >> 16) & 255, color >> 24);
        mVertices.push_back({ { point.x(), point.y(), point.z() }, rgba / 255.f });
    }

    void DebugDraw::vertex(const float* pos, unsigned color, const float*)
    {
        vertex(pos, color);
    }

    void DebugDraw::vertex(float x, float y, float z, unsigned color, float, float)
    {
        vertex(x, y, z, color);
    }

    void DebugDraw::end()
    {
        const auto& vertices = mVertices;
        switch (mMode)
        {
            case DU_DRAW_POINTS:
                for (const auto& v : vertices)
                    mGroup.marker(v, std::max(1.f, mSize));
                break;
            case DU_DRAW_LINES:
                for (std::size_t i = 1; i < vertices.size(); i += mStrip ? 1 : 2)
                    mGroup.line(vertices[i - 1], vertices[i]);
                break;
            case DU_DRAW_TRIS:
                mGroup.mTriangles.insert(
                    mGroup.mTriangles.end(), vertices.begin(), vertices.end() - vertices.size() % 3);
                break;
            case DU_DRAW_QUADS:
                for (std::size_t i = 0; i + 3 < vertices.size(); i += 4)
                    for (int index : { 0, 1, 2, 0, 2, 3 })
                        mGroup.mTriangles.push_back(vertices[i + index]);
                break;
        }
    }
}
