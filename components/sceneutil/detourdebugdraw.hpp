#ifndef NUMIDIUM_COMPONENTS_SCENEUTIL_DETOURDEBUGDRAW_H
#define NUMIDIUM_COMPONENTS_SCENEUTIL_DETOURDEBUGDRAW_H

#include <DebugDraw.h>
#include <components/misc/vector.hpp>

#include <components/render/debuggeometry.hpp>

namespace SceneUtil
{
    class DebugDraw : public duDebugDraw
    {
    public:
        explicit DebugDraw(Render::DebugGeometry& group, const Misc::Vec3f& shift, float recastInvertedScaleFactor);

        void depthMask(bool state) override;

        void texture(bool state) override;

        void beginStrip();

        void begin(duDebugDrawPrimitives prim, float size) override;

        void vertex(const float* pos, unsigned int color) override;

        void vertex(const float x, const float y, const float z, unsigned int color) override;

        void vertex(const float* pos, unsigned int color, const float* uv) override;

        void vertex(
            const float x, const float y, const float z, unsigned int color, const float u, const float v) override;

        void end() override;

    private:
        Render::DebugGeometry& mGroup;
        Misc::Vec3f mShift;
        float mRecastInvertedScaleFactor;
        duDebugDrawPrimitives mMode = DU_DRAW_LINES;
        float mSize = 1;
        bool mStrip = false;
        std::vector<Render::DebugVertex> mVertices;
    };
}
#endif
