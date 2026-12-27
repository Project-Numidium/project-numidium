#ifndef NUMIDIUM_MWLUAV2_CLASSES_WIDGETCLICKS_HPP
#define NUMIDIUM_MWLUAV2_CLASSES_WIDGETCLICKS_HPP

#include <algorithm>
#include <memory>

#include <SDL3/SDL_events.h>

namespace LuaV2
{
    template <class Widget>
    class WidgetClicks
    {
    public:
        Uint8 press(const SDL_MouseButtonEvent& button, const Widget* target)
        {
            // SDL handles timing and distance, but its sequence can span several widgets.
            const bool continues = button.clicks > 1 && button.which == mDevice && button.button == mButton
                && target && mTarget.lock().get() == target;
            mTarget.reset();
            return continues ? static_cast<Uint8>(std::min<int>(button.clicks, mCount + 1)) : 1;
        }

        void complete(const SDL_MouseButtonEvent& press, const std::shared_ptr<Widget>& target)
        {
            mTarget = target;
            mDevice = press.which;
            mButton = press.button;
            mCount = press.clicks;
        }

    private:
        std::weak_ptr<Widget> mTarget;
        SDL_MouseID mDevice = 0;
        Uint8 mButton = 0;
        Uint8 mCount = 0;
    };
}

#endif
