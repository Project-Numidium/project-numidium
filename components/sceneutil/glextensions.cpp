#include "glextensions.hpp"

#include <osg/GraphicsContext>

namespace SceneUtil
{
    namespace
    {
        auto& extensions()
        {
            static std::set<osg::observer_ptr<osg::GLExtensions>> instances;
            return instances;
        }

        class GLExtensionsObserver : public osg::Observer
        {
        public:
            ~GLExtensionsObserver() override
            {
                for (auto& ptr : extensions())
                {
                    osg::ref_ptr<osg::GLExtensions> ref;
                    if (ptr.lock(ref))
                        ref->removeObserver(this);
                }
            }

            void objectDeleted(void* referenced) override
            {
                extensions().erase(static_cast<osg::GLExtensions*>(referenced));
            }
        };
    }

    bool glExtensionsReady()
    {
        return !extensions().empty();
    }

    osg::GLExtensions& getGLExtensions()
    {
        if (extensions().empty())
            throw std::runtime_error(
                "GetGLExtensionsOperation was not used when the current context was created or there is no current "
                "context");
        return **extensions().begin();
    }

    GetGLExtensionsOperation::GetGLExtensionsOperation()
        : GraphicsOperation("GetGLExtensionsOperation", false)
    {
    }

    void GetGLExtensionsOperation::operator()(osg::GraphicsContext* graphicsContext)
    {
        // Only the editor realizes a graphics context. Destroy the observer before the set.
        auto [itr, _] = extensions().emplace(graphicsContext->getState()->get<osg::GLExtensions>());
        static GLExtensionsObserver observer;
        (*itr)->addObserver(&observer);
    }
}
