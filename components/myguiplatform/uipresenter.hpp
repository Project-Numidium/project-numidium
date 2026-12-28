#ifndef NUMIDIUM_MYGUIPLATFORM_UIPRESENTER_HPP
#define NUMIDIUM_MYGUIPLATFORM_UIPRESENTER_HPP

#include <memory>
#include <osg/FrameStamp>
#include <osg/Texture2D>
#include <vector>

#include <functional>
#include <span>

struct SDL_Window;
namespace MyGUI
{
    struct Vertex;
}

namespace MyGUIPlatform
{
    enum class Blend
    {
        Alpha,
        Additive,
        Premultiplied,
    };

    // Keep the layout data immutable until the presenter has staged the vertices.
    struct RgbaStream;
    struct Batch
    {
        osg::ref_ptr<osg::Texture2D> mTexture;
        std::shared_ptr<const RgbaStream> mStream;
        std::shared_ptr<const std::vector<MyGUI::Vertex>> mVertices;
        Blend mBlend = Blend::Alpha;
        size_t mVertexCount = 0;
    };

    class UiPresenter : public osg::Referenced
    {
    public:
        using Screenshot = std::function<void(const osg::Image&)>;
        virtual void beforeInput() = 0;
        virtual bool ownsWorld() const = 0;
        void setCollector(std::function<void()> collector) { mCollect = std::move(collector); }
        void collect()
        {
            if (mCollect)
                mCollect();
        }
        virtual void present(osg::FrameStamp* stamp, bool uiOnly) = 0;
        virtual void capture(Screenshot callback) = 0;
        virtual void initialize(SDL_Window* window) = 0;
        virtual void draw(std::span<const Batch> batches) = 0;

    private:
        std::function<void()> mCollect;
    };
}

#endif
