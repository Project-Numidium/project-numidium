#ifndef MWINPUT_GYROMANAGER
#define MWINPUT_GYROMANAGER

#include <array>
#include <components/misc/vector.hpp>

namespace MWInput
{
    class GyroManager
    {
    public:
        Misc::Vec2f update(float dt, std::array<float, 3> values) const;

        void setGuiCursorEnabled(bool enabled) { mGuiCursorEnabled = enabled; }

    private:
        bool mGuiCursorEnabled = true;
    };
}

#endif // !MWINPUT_GYROMANAGER
