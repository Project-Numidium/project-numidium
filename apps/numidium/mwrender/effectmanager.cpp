#include "effectmanager.hpp"
#include <components/misc/rotation.hpp>
#include <components/misc/vector.hpp>

#include <cmath>

#include <components/misc/resourcehelpers.hpp>
#include <components/resource/imagemanager.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/resource/scenemanager.hpp>
#include <components/resource/scenemodel.hpp>
#include <components/sceneutil/actorbindings.hpp>
#include <components/sceneutil/placement.hpp>

#include "animation.hpp"
#include "vismask.hpp"

#include <algorithm>

namespace MWRender
{

    Render::TextureFrames loadEnchantTextures(Resource::ResourceSystem& resources)
    {
        auto frames = std::make_shared<std::vector<Render::TexturePtr>>();
        for (unsigned i = 0; i < 32; ++i)
        {
            auto path = std::string("textures/magicitem/caust") + (i < 10 ? "0" : "") + std::to_string(i) + ".dds";
            frames->push_back(resources.getImageManager()->getImage(VFS::Path::Normalized(path)));
        }
        return frames;
    }

    EffectModel::EffectModel(Resource::ResourceSystem& resources, VFS::Path::NormalizedView path,
        std::string_view texture, bool spin, bool magic, bool ambient)
        : mResources(resources)
        , mModel(std::make_shared<SceneUtil::Placement>())
        , mSpin(spin)
        , mRoot(std::make_shared<SceneUtil::Placement>())
    {
        auto instance = resources.getSceneManager()->getInstance(path);
        Render::TexturePtr image;
        if (!texture.empty())
            image = resources.getImageManager()->getImage(
                Misc::ResourceHelpers::correctTexturePath(VFS::Path::Normalized(texture), *resources.getVFS()));
        instance->configureEffect(image, magic, ambient);
        mBindings = std::make_shared<SceneUtil::ActorBindings>(instance);
        mPose = std::make_shared<AnimationPose>(*mBindings);
        mRoot->setNodeMask(Mask_Effect);
        mRoot->addChild(mModel);
        sample(0., 0.f);
    }

    void EffectModel::attach(std::string_view name, VFS::Path::NormalizedView path)
    {
        if (const auto parent = mBindings->find(name))
        {
            auto child = mResources.getSceneManager()->getInstance(path);
            mBindings->mount(parent, std::move(child), glm::dmat4(1.));
            sample(mTime, static_cast<float>(mTime));
        }
    }

    void EffectModel::glow(const Misc::Vec4f& color)
    {
        if (!mFrames)
            mFrames = loadEnchantTextures(mResources);
        mTint = { color.r(), color.g(), color.b() };
        sample(mTime, static_cast<float>(mTime));
    }

    void EffectModel::light(const Misc::Vec4f& color, float radius)
    {
        if (!mLight)
        {
            mLight = std::make_shared<SceneUtil::Placement>();
            mLight->setNodeMask(Mask_Lighting);
            mRoot->addChild(mLight);
        }
        auto model = std::make_shared<Render::StaticModel>();
        model->mScene.mRoots.push_back(0);
        model->mScene.mNodes.emplace_back().mLight
            = Render::PointLight{ { color.r(), color.g(), color.b(), color.a() }, radius };
        mLight->setStaticModel(std::move(model), true);
    }

    float EffectModel::duration() const
    {
        return mBindings->model()->mDuration;
    }
    void EffectModel::advance(float dt)
    {
        sample(mTime + dt, static_cast<float>(mTime + dt));
    }

    void EffectModel::sample(double time, float clipTime)
    {
        mTime = time;
        if (mSpin)
            mModel->setAttitude(Misc::Rotation(time * 2. * std::numbers::pi, Misc::Vec3f(0, -1, 0)));
        mPose->update(time, glm::vec3(0), clipTime);
        Render::TexturePtr glow;
        if (mFrames)
            glow = (*mFrames)[static_cast<size_t>(std::fmod(std::max(0., time) * 16., double(mFrames->size())))];
        mModel->setStaticModel(mBindings->presentation(1.f, glow, mTint, mFrames), true);
    }

    EffectManager::EffectManager(Resource::ResourceSystem* resourceSystem)
        : mResourceSystem(resourceSystem)
    {
    }
    EffectManager::~EffectManager() = default;

    void EffectManager::addEffect(VFS::Path::NormalizedView model, std::string_view textureOverride,
        const Misc::Vec3f& worldPosition, float scale, bool isMagicVFX, bool useAmbientLight, std::string_view effectId,
        bool loop)
    {
        auto instance = std::make_shared<EffectModel>(
            *mResourceSystem, model, textureOverride, false, isMagicVFX, useAmbientLight);
        instance->mRoot->setPosition(worldPosition);
        instance->mRoot->setScale({ scale, scale, scale });
        mEffects.push_back({ std::string(effectId), loop, std::move(instance) });
    }

    void EffectManager::removeEffect(std::string_view effectId)
    {
        std::erase_if(mEffects, [&](const auto& effect) { return effect.mEffectId == effectId; });
    }

    void EffectManager::update(float dt)
    {
        std::erase_if(mEffects, [dt](Effect& effect) {
            effect.mTime += dt;
            const float length = effect.mModel->duration();
            if (!effect.mLoop && effect.mTime >= length)
                return true;
            const double clip = length > 0 ? std::fmod(effect.mTime, length) : effect.mTime;
            effect.mModel->sample(effect.mTime, static_cast<float>(clip));
            return false;
        });
    }

    void EffectManager::appendRoots(std::vector<SceneUtil::PlacementPtr>& roots)
    {
        for (const auto& effect : mEffects)
            roots.push_back(effect.mModel->mRoot);
        std::erase_if(mExternal, [&](const auto& ref) {
            if (auto effect = ref.lock())
            {
                roots.push_back(effect->mRoot);
                return false;
            }
            return true;
        });
    }

    void EffectManager::clear()
    {
        mEffects.clear();
    }
}
