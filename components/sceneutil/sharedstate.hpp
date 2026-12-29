#ifndef NUMIDIUM_COMPONENTS_SCENEUTIL_SHAREDSTATE_HPP
#define NUMIDIUM_COMPONENTS_SCENEUTIL_SHAREDSTATE_HPP

#include <osg/NodeVisitor>
#include <osg/Texture>

#include <set>

namespace SceneUtil
{
    // EditorSceneManager serializes access. Dynamic states belong to their controllers.
    class SharedState final : public osg::NodeVisitor
    {
        struct Compare
        {
            bool operator()(const osg::ref_ptr<osg::Texture>& a, const osg::ref_ptr<osg::Texture>& b) const
            {
                return a->compare(*b) < 0;
            }

            bool operator()(const osg::ref_ptr<osg::StateSet>& a, const osg::ref_ptr<osg::StateSet>& b) const
            {
                return a->compare(*b, true) < 0;
            }
        };

        std::set<osg::ref_ptr<osg::Texture>, Compare> mTextures;
        std::set<osg::ref_ptr<osg::StateSet>, Compare> mStates;

    public:
        SharedState()
            : osg::NodeVisitor(TRAVERSE_ALL_CHILDREN)
        {
            setNodeMaskOverride(~0u);
        }

        std::size_t getNumSharedTextures() const { return mTextures.size(); }
        std::size_t getNumSharedStateSets() const { return mStates.size(); }

        void apply(osg::Node& node) override
        {
            auto* state = node.getStateSet();
            if (state && state->getDataVariance() == osg::Object::STATIC)
            {
                for (unsigned unit = 0; unit < state->getNumTextureAttributeLists(); ++unit)
                {
                    auto* attribute = state->getTextureAttributePair(unit, osg::StateAttribute::TEXTURE);
                    if (!attribute || attribute->first->getDataVariance() == osg::Object::DYNAMIC)
                        continue;
                    auto* texture = dynamic_cast<osg::Texture*>(attribute->first.get());
                    if (!texture)
                        continue;
                    const auto [found, added] = mTextures.emplace(texture);
                    if (!added && found->get() != texture)
                        state->setTextureAttribute(unit, found->get(), attribute->second);
                }
                const auto [found, added] = mStates.emplace(state);
                if (!added && found->get() != state)
                    node.setStateSet(found->get());
            }
            traverse(node);
        }

        void prune()
        {
            const auto unused = [](const auto& item) { return item->referenceCount() == 1; };
            std::erase_if(mStates, unused);
            std::erase_if(mTextures, unused);
        }

        void clearCache()
        {
            mStates.clear();
            mTextures.clear();
        }

        void releaseGLObjects(osg::State* state) const
        {
            for (const auto& item : mStates)
                item->releaseGLObjects(state);
            for (const auto& texture : mTextures)
                texture->releaseGLObjects(state);
        }
    };
}

#endif
