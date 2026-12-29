#ifndef NUMIDIUM_SCENEUTIL_CONTROLLERSOURCE_HPP
#define NUMIDIUM_SCENEUTIL_CONTROLLERSOURCE_HPP

namespace SceneUtil
{
    class ControllerSource
    {
    public:
        virtual ~ControllerSource() = default;
        virtual float getValue(double simulationTime) = 0;
    };

    class FrameTimeSource : public ControllerSource
    {
    public:
        float getValue(double simulationTime) override { return static_cast<float>(simulationTime); }
    };
}

#endif
