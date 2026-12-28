#include "removedalphafunc.hpp"

#include <cassert>

#include <osg/State>

namespace Shader
{
    osg::ref_ptr<RemovedAlphaFunc> RemovedAlphaFunc::getInstance(GLenum func)
    {
        assert(func >= GL_NEVER && func <= GL_ALWAYS);
        static const auto instances = [] {
            std::array<osg::ref_ptr<RemovedAlphaFunc>, GL_ALWAYS - GL_NEVER + 1> values;
            for (GLenum op = GL_NEVER; op <= GL_ALWAYS; ++op)
                values[op - GL_NEVER] = new RemovedAlphaFunc(static_cast<osg::AlphaFunc::ComparisonFunction>(op), 1.f);
            return values;
        }();
        return instances[func - GL_NEVER];
    }
}
