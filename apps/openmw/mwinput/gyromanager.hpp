#ifndef MWINPUT_GYROMANAGER
#define MWINPUT_GYROMANAGER

#include <array>
#include <osg/Vec2f>

namespace MWInput
{
    class GyroManager
    {
    public:
        osg::Vec2f update(float dt, std::array<float, 3> values) const;

        void setGuiCursorEnabled(bool enabled) { mGuiCursorEnabled = enabled; }

    private:
        bool mGuiCursorEnabled = true;
    };
}

#endif // !MWINPUT_GYROMANAGER
