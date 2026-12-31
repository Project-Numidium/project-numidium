#ifndef NUMIDIUM_MWRENDER_VSGMORPH_HPP
#define NUMIDIUM_MWRENDER_VSGMORPH_HPP

#include <components/render/morph.hpp>
#include <vsg/nodes/Group.h>
#include <vsg/nodes/VertexIndexDraw.h>
#include <vsg/state/ImageInfo.h>

namespace SceneUtil
{
    class WorkQueue;
}

namespace MWRender
{
    class VsgMorph
    {
        struct Impl;
        std::unique_ptr<Impl> mImpl;

    public:
        VsgMorph(std::shared_ptr<const Render::MorphState> state, vsg::VertexIndexDraw& draw,
            const Render::TexturePtr& base, bool compute);
        ~VsgMorph();
        vsg::ref_ptr<vsg::ImageInfo> base() const;
        vsg::ref_ptr<vsg::ImageInfo> normal() const;
        vsg::ref_ptr<vsg::Node> commands() const;
        void update(const std::shared_ptr<const Render::MorphState>& state, SceneUtil::WorkQueue& queue);
    };
}
#endif
