#ifndef NUMIDIUM_COMPONENTS_RENDER_SCENESOURCE_HPP
#define NUMIDIUM_COMPONENTS_RENDER_SCENESOURCE_HPP

namespace Render
{
    struct Hierarchy;

    struct FrameTime
    {
        unsigned mFrame;
        double mReference;
        double mSimulation;
        bool mAdvance;
    };

    // Sample on the update thread after gameplay has advanced. The source owns the returned scene.
    class SceneSource
    {
    public:
        virtual ~SceneSource() = default;
        virtual const Hierarchy& sample(FrameTime time) = 0;
    };
}

#endif
