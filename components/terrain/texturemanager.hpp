#ifndef NUMIDIUM_COMPONENTS_TERRAIN_TEXTUREMANAGER_H
#define NUMIDIUM_COMPONENTS_TERRAIN_TEXTUREMANAGER_H

#include <osg/Texture2D>

#include <components/resource/sceneresource.hpp>
#include <components/vfs/pathutil.hpp>

namespace Resource
{
    class EditorSceneManager;
}

namespace Terrain
{

    class TextureManager : public Resource::SceneResourceManager<std::string, osg::Texture2D>
    {
    public:
        explicit TextureManager(Resource::EditorSceneManager* sceneMgr, double expiryDelay);

        void updateTextureFiltering();

        osg::ref_ptr<osg::Texture2D> getTexture(VFS::Path::NormalizedView name);

        void reportStats(unsigned int frameNumber, Misc::FrameStats* stats) const override;

    private:
        Resource::EditorSceneManager* mSceneManager;
    };

}

#endif
