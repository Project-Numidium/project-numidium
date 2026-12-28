#ifndef NUMIDIUM_MYGUIPLATFORM_UIPRESENTER_HPP
#define NUMIDIUM_MYGUIPLATFORM_UIPRESENTER_HPP

#include <osg/GraphicsContext>
#include <osg/Texture2D>

#include <functional>
#include <span>

struct SDL_Window;

namespace MyGUIPlatform
{
    // Ordered, clipped triangles from the GUI layout pass. The array owns the
    // bytes referenced by the VBO. Live textures may change on the next frame.
    struct Batch
    {
        osg::ref_ptr<osg::Texture2D> mTexture;
        osg::ref_ptr<osg::VertexBufferObject> mVertexBuffer;
        osg::ref_ptr<osg::Array> mArray;
        osg::ref_ptr<osg::StateSet> mStateSet;
        size_t mVertexCount;
    };

    class UiPresenter : public osg::Referenced
    {
    public:
        using Screenshot = std::function<void(const osg::Image&)>;
        static UiPresenter* get(osg::GraphicsContext* context)
        {
            return context ? dynamic_cast<UiPresenter*>(context->getUserData()) : nullptr;
        }

        virtual bool ownsWorld() const = 0;
        virtual void present(osg::GraphicsContext& context, bool uiOnly) = 0;
        virtual void capture(Screenshot callback) = 0;
        virtual void initialize(SDL_Window* window) = 0;
        virtual void draw(osg::State& state, std::span<const Batch> batches) = 0;
    };
}

#endif
