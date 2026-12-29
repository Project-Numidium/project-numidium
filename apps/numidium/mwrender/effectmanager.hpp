#ifndef NUMIDIUM_MWRENDER_EFFECTMANAGER_H
#define NUMIDIUM_MWRENDER_EFFECTMANAGER_H

#include <memory>
#include <vector>

#include <components/render/texture.hpp>
#include <glm/vec3.hpp>
#include <osg/Vec4f>

#include <components/vfs/pathutil.hpp>

namespace osg
{
    class Group;
    class Vec3f;
}

namespace SceneUtil
{
    class Placement;
    class ActorBindings;
}
namespace Resource
{
    class ResourceSystem;
}

namespace MWRender
{
    class AnimationPose;

    // A live model can outlast a cell or be released by its simulation owner.
    class EffectModel
    {
        Resource::ResourceSystem& mResources;
        std::shared_ptr<SceneUtil::ActorBindings> mBindings;
        std::shared_ptr<AnimationPose> mPose;
        std::shared_ptr<SceneUtil::Placement> mModel, mLight;
        Render::TextureFrames mFrames;
        glm::vec3 mTint{ 1.f };
        double mTime = 0.;
        bool mSpin = false;

    public:
        std::shared_ptr<SceneUtil::Placement> mRoot;
        EffectModel(Resource::ResourceSystem& resources, VFS::Path::NormalizedView path, std::string_view texture,
            bool spin, bool magic = true, bool ambient = true);
        void attach(std::string_view name, VFS::Path::NormalizedView path);
        void glow(const osg::Vec4f& color);
        void light(const osg::Vec4f& color, float radius);
        void sample(double time, float clipTime);
        void advance(float dt);
        float duration() const;
    };

    Render::TextureFrames loadEnchantTextures(Resource::ResourceSystem& resources);

    // Note: effects attached to another object should be managed by MWRender::Animation::addEffect.
    // This class manages "free" effects, i.e. attached to a dedicated scene node in the world.
    class EffectManager
    {
    public:
        EffectManager(Resource::ResourceSystem* resourceSystem);
        EffectManager(const EffectManager&) = delete;
        ~EffectManager();

        /// Add an effect. When it's finished playing, it will be removed automatically.
        void addEffect(VFS::Path::NormalizedView model, std::string_view textureOverride,
            const osg::Vec3f& worldPosition, float scale, bool isMagicVFX = true, bool useAmbientLight = true,
            std::string_view effectId = {}, bool loop = false);

        void removeEffect(std::string_view effectId);

        void update(float dt);
        void appendRoots(std::vector<std::shared_ptr<SceneUtil::Placement>>& roots);
        void track(const std::shared_ptr<EffectModel>& effect) { mExternal.push_back(effect); }

        /// Remove all effects
        void clear();

    private:
        struct Effect
        {
            std::string mEffectId;
            bool mLoop;
            std::shared_ptr<EffectModel> mModel;
            double mTime = 0.;
        };

        std::vector<Effect> mEffects;

        std::vector<std::weak_ptr<EffectModel>> mExternal;
        Resource::ResourceSystem* mResourceSystem;
    };

}

#endif
