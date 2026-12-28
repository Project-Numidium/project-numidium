#ifndef NUMIDIUM_COMPONENTS_RESOURCE_SCENERESOURCE_HPP
#define NUMIDIUM_COMPONENTS_RESOURCE_SCENERESOURCE_HPP

#include "resourcemanager.hpp"

#include <osg/Node>

namespace Resource
{
    // Only caches that own objects in the legacy scene graph have context resources.
    struct SceneResource
    {
        virtual ~SceneResource() = default;
        virtual void releaseGLObjects(osg::State* state) = 0;
    };

    template <class Key, class Object>
    class SceneResourceManager : public GenericResourceManager<Key, osg::ref_ptr<Object>>, public SceneResource
    {
    public:
        using GenericResourceManager<Key, osg::ref_ptr<Object>>::GenericResourceManager;

        void releaseGLObjects(osg::State* state) override
        {
            this->mCache->call([state](const auto&, Object* object) {
                if (object)
                    object->releaseGLObjects(state);
            });
        }
    };

    template <class Key>
    using NodeResourceManager = SceneResourceManager<Key, osg::Node>;
}

#endif
