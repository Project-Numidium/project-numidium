#ifndef NUMIDIUM_MYGUIPLATFORM_UIPRESENTER_HPP
#define NUMIDIUM_MYGUIPLATFORM_UIPRESENTER_HPP

#include <components/misc/performance.hpp>
#include <components/render/image.hpp>
#include <components/render/scenesource.hpp>

#include <functional>
#include <span>
#include <utility>

struct SDL_Window;

namespace MyGUIPlatform
{
    struct Batch;

    class UiPresenter
    {
    public:
        Misc::Performance mPerformance;
        using Screenshot = std::function<void(Render::ImagePtr)>;
        virtual ~UiPresenter() = default;
        virtual void beforeInput() = 0;
        virtual bool ownsWorld() const = 0;
        void setCollector(std::function<void()> collector) { mCollect = std::move(collector); }
        void collect()
        {
            if (mCollect)
                mCollect();
        }
        virtual void present(Render::FrameTime frameTime, bool uiOnly) = 0;
        virtual void capture(Screenshot callback) = 0;
        virtual void initialize(SDL_Window* window) = 0;
        virtual void draw(std::span<const Batch> batches) = 0;

    private:
        std::function<void()> mCollect;
    };
}

#endif
