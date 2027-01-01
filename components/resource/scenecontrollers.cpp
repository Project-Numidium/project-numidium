#include "scenecontrollers.hpp"
#include <components/misc/vector.hpp>

#include "imagemanager.hpp"

#include <components/misc/convert.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/nif/niffile.hpp>
#include <components/nif/particle.hpp>
#include <components/nif/texture.hpp>

#include <glm/gtc/matrix_transform.hpp>

#include <unordered_set>

namespace Resource
{
    namespace
    {
        using namespace Nif;
        using Node = Render::SceneNode;

        template <class T>
        FloatInterpolator scalar(const T& ctrl, float fallback = 1.f)
        {
            if (!ctrl.mInterpolator.empty() && ctrl.mInterpolator->mRecordType == RC_NiFloatInterpolator)
                return static_cast<const NiFloatInterpolator*>(ctrl.mInterpolator.getPtr());
            return FloatInterpolator(ctrl.mData.empty() ? nullptr : ctrl.mData->mKeyList, fallback);
        }

        size_t targetIndex(const SceneModel& model, const NiAVObjectPtr& target)
        {
            if (!target.empty())
                for (size_t i = 0; i < model.mScene.mNodes.size(); ++i)
                    if (model.mScene.mNodes[i].mId == std::uint64_t(target->mRecordIndex) + 1)
                        return i;
            return Render::NoParent;
        }

        // A sprite emitter is copied with the instance. Neither live particles nor random
        // numbers are shared between placements or with gameplay.
        struct Emitter
        {
            struct Sprite
            {
                glm::vec3 mPosition, mVelocity;
                float mAge, mLifetime, mSize;
            };
            struct Force
            {
                glm::vec3 mPosition, mDirection;
                float mForce, mDecay;
                bool mPoint;
            };
            std::vector<Sprite> mLive;
            std::vector<Force> mForces;
            Vec4Interpolator mColors;
            glm::vec3 mBox;
            glm::vec4 mColor;
            size_t mQuota;
            float mStart, mStop, mRate, mLifetime, mVariation, mSize, mSpeed, mSpeedVariation;
            float mAngle, mSpread, mPitch, mPitchSpread;
            float mGrow = 0, mFade = 0, mSpin = 0, mRemainder = 0;
            std::optional<double> mLast;
            uint32_t mSeed;

            Emitter(const NiParticleSystemController& c, const NiParticlesData* data)
                : mBox(Misc::Convert::toGlm(c.mEmitterDimensions))
                , mColor(Misc::Convert::toGlm(c.mInitialColor))
                , mQuota(data ? data->mNumParticles : c.mParticles.size())
                , mStart(c.mEmitStartTime)
                , mStop(c.mEmitStopTime)
                , mRate(c.mBirthRate)
                , mLifetime(c.mLifetime)
                , mVariation(c.mLifetimeVariation)
                , mSize(c.mInitialSize)
                , mSpeed(c.mSpeed)
                , mSpeedVariation(c.mSpeedVariation)
                , mAngle(c.mPlanarAngle)
                , mSpread(c.mPlanarAngleVariation)
                , mPitch(c.mDeclination)
                , mPitchSpread(c.mDeclinationVariation)
                , mSeed(c.mRecordIndex + 1)
            {
                const float life = mLifetime + mVariation * .5f;
                if (!c.noAutoAdjust())
                    mRate = life > 0 ? c.mParticles.size() / life : 0;
                std::unordered_set<const NiParticleModifier*> seen;
                for (auto mod = c.mModifier; !mod.empty() && seen.insert(mod.getPtr()).second; mod = mod->mNext)
                {
                    if (auto* grow = dynamic_cast<const NiParticleGrowFade*>(mod.getPtr()))
                    {
                        mGrow = grow->mGrowTime;
                        mFade = grow->mFadeTime;
                    }
                    else if (auto* color = dynamic_cast<const NiParticleColorModifier*>(mod.getPtr());
                             color && !color->mData.empty())
                        mColors = Vec4Interpolator(color->mData->mKeyMap);
                    else if (auto* gravity = dynamic_cast<const NiGravity*>(mod.getPtr()))
                        mForces.push_back(
                            { Misc::Convert::toGlm(gravity->mPosition), Misc::Convert::toGlm(gravity->mDirection),
                                gravity->mForce, gravity->mDecay, gravity->mType == ForceType::Point });
                    else if (auto* rotation = dynamic_cast<const NiParticleRotation*>(mod.getPtr()))
                        mSpin = rotation->mRotationSpeed;
                }
                if (c.mRecordType == RC_NiBSPArrayController && c.emitAtVertex())
                    vertices(c.mEmitter);
                if (!data)
                    return;
                for (size_t i = 0; i < data->mActiveCount && i < c.mParticles.size(); ++i)
                {
                    const auto& p = c.mParticles[i];
                    if (p.mLifespan > 0 && p.mCode < data->mVertices.size())
                        mLive.push_back({ Misc::Convert::toGlm(data->mVertices[p.mCode]),
                            Misc::Convert::toGlm(p.mVelocity), std::max(0.f, p.mAge), p.mLifespan,
                            mSize * (p.mCode < data->mSizes.size() ? data->mSizes[p.mCode] : 1.f) });
                }
            }

            std::optional<FloatInterpolator> mRateKeys;
            std::optional<BoolInterpolator> mEnabled;
            enum class Volume
            {
                Box,
                Sphere,
                Cylinder
            };
            Volume mVolume = Volume::Box;
            std::vector<glm::vec3> mVertices;

            void vertices(const NiAVObjectPtr& object)
            {
                if (!object.empty())
                    if (const auto* shape = dynamic_cast<const NiGeometry*>(object.getPtr());
                        shape && !shape->mData.empty())
                        for (const auto& point : shape->mData->mVertices)
                            mVertices.push_back(Misc::Convert::toGlm(point));
            }

            Emitter(const NiParticleSystem& system, const NiPSysEmitter& source, const NiPSysEmitterCtlr& c)
                : mBox(0.f)
                , mColor(Misc::Convert::toGlm(source.mInitialColor))
                , mQuota(0)
                , mStart(c.mTimeStart)
                , mStop(c.mTimeStop)
                , mRate(0)
                , mLifetime(source.mLifespan)
                , mVariation(source.mLifespanVariation)
                , mSize(source.mInitialRadius)
                , mSpeed(source.mSpeed)
                , mSpeedVariation(source.mSpeedVariation)
                , mAngle(source.mPlanarAngle)
                , mSpread(source.mPlanarAngleVariation)
                , mPitch(source.mDeclination)
                , mPitchSpread(source.mDeclinationVariation)
                , mSeed(c.mRecordIndex + 1)
            {
                if (!system.mData.empty())
                    mQuota = system.mData->mNumVertices;
                if (!c.mInterpolator.empty() && c.mInterpolator->mRecordType == RC_NiFloatInterpolator)
                    mRateKeys.emplace(static_cast<const NiFloatInterpolator*>(c.mInterpolator.getPtr()));
                if (!c.mVisInterpolator.empty() && c.mVisInterpolator->mRecordType == RC_NiBoolInterpolator)
                    mEnabled.emplace(static_cast<const NiBoolInterpolator*>(c.mVisInterpolator.getPtr()));
                if (const auto* box = dynamic_cast<const NiPSysBoxEmitter*>(&source))
                    mBox = { box->mWidth, box->mDepth, box->mHeight };
                else if (const auto* sphere = dynamic_cast<const NiPSysSphereEmitter*>(&source))
                {
                    mVolume = Volume::Sphere;
                    mBox = glm::vec3(2.f * sphere->mRadius);
                }
                else if (const auto* cylinder = dynamic_cast<const NiPSysCylinderEmitter*>(&source))
                {
                    mVolume = Volume::Cylinder;
                    mBox = { 2.f * cylinder->mRadius, 2.f * cylinder->mRadius, cylinder->mHeight };
                }
                else if (const auto* mesh = dynamic_cast<const NiPSysMeshEmitter*>(&source);
                         mesh && !mesh->mEmitterMeshes.empty())
                    vertices(mesh->mEmitterMeshes.front());
                for (const auto& link : system.mModifiers)
                {
                    if (link.empty() || !link->mActive)
                        continue;
                    if (auto* grow = dynamic_cast<const NiPSysGrowFadeModifier*>(link.getPtr()))
                    {
                        mGrow = grow->mGrowTime;
                        mFade = grow->mFadeTime;
                    }
                    else if (auto* color = dynamic_cast<const NiPSysColorModifier*>(link.getPtr());
                             color && !color->mData.empty())
                        mColors = Vec4Interpolator(color->mData->mKeyMap);
                    else if (auto* gravity = dynamic_cast<const NiPSysGravityModifier*>(link.getPtr()))
                        mForces.push_back({ {}, Misc::Convert::toGlm(gravity->mGravityAxis), gravity->mStrength,
                            gravity->mDecay, gravity->mForceType == ForceType::Point });
                }
            }

            glm::vec3 position()
            {
                if (!mVertices.empty())
                    return mVertices[static_cast<size_t>(random() * mVertices.size()) % mVertices.size()];
                glm::vec3 pos;
                do
                {
                    pos = { random() - .5f, random() - .5f, random() - .5f };
                } while ((mVolume == Volume::Sphere && glm::dot(pos, pos) > .25f)
                    || (mVolume == Volume::Cylinder && pos.x * pos.x + pos.y * pos.y > .25f));
                return pos * mBox;
            }

            float random()
            {
                mSeed = mSeed * 1664525u + 1013904223u;
                return static_cast<float>(mSeed >> 8) / 16777216.f;
            }

            void operator()(Node& node, float input, double time, const glm::dmat4& emitter)
            {
                const float dt = static_cast<float>(std::clamp(time - mLast.value_or(time), 0., 1.));
                mLast = time;
                std::erase_if(mLive, [dt](Sprite& p) { return (p.mAge += dt) >= p.mLifetime; });
                if (input >= mStart && input < mStop && emitter[3].w != 0 && (!mEnabled || mEnabled->interpKey(input)))
                {
                    mRemainder += dt * std::max(0.f, mRateKeys ? mRateKeys->interpKey(input) : mRate);
                    for (; mRemainder >= 1 && mLive.size() < mQuota; --mRemainder)
                    {
                        const float a = mAngle + mSpread * (random() * 2 - 1);
                        const float b = mPitch + mPitchSpread * (random() * 2 - 1);
                        const glm::vec3 dir(std::cos(a) * std::sin(b), std::sin(a) * std::sin(b), std::cos(b));
                        mLive.push_back({ glm::vec3(emitter * glm::dvec4(position(), 1.)),
                            glm::mat3(emitter) * dir * (mSpeed + mSpeedVariation * (random() - .5f)), 0,
                            std::max(1e-6f, mLifetime + mVariation * random()), mSize });
                    }
                    mRemainder -= std::floor(mRemainder);
                }
                auto& output = *node.mParticles;
                output.clear();
                for (auto& p : mLive)
                {
                    for (const auto& force : mForces)
                    {
                        const auto delta = force.mPosition - p.mPosition;
                        auto dir = force.mPoint ? delta : force.mDirection;
                        if (glm::length(dir) < 1e-6f)
                            continue;
                        dir = glm::normalize(dir);
                        const float distance = force.mPoint ? glm::length(delta) : std::abs(glm::dot(dir, delta));
                        p.mVelocity += dir * (dt * 1.6f * force.mForce * std::exp(-distance * force.mDecay));
                    }
                    p.mPosition += p.mVelocity * dt;
                    const auto color
                        = mColors.empty() ? mColor : Misc::Convert::toGlm(mColors.interpKey(p.mAge / p.mLifetime));
                    float size = p.mSize;
                    if (p.mAge < mGrow)
                        size *= p.mAge / mGrow;
                    if (p.mLifetime - p.mAge < mFade)
                        size *= (p.mLifetime - p.mAge) / mFade;
                    const float x = std::cos(p.mAge * mSpin), y = std::sin(p.mAge * mSpin);
                    output.push_back({ { p.mPosition.x, p.mPosition.y, p.mPosition.z, size },
                        { color.r, color.g, color.b, color.a }, { 0, 0, 1, 1 }, { x, y, 0, 0 }, { -y, x, 0, 0 } });
                }
            }
        };

        void addEmitter(SceneModel& model, size_t index, const NiParticleSystem& system,
            const NiPSysEmitterCtlr& c, const NiControllerSequence* sequence)
        {
            auto& node = model.mScene.mNodes[index];
            for (const auto& item : system.mModifiers)
            {
                if (item.empty() || c.mModifierName != item->mName)
                    continue;
                auto* source = dynamic_cast<const NiPSysEmitter*>(item.getPtr());
                if (!source)
                    continue;
                size_t target = Render::NoParent;
                if (const auto* volume = dynamic_cast<const NiPSysVolumeEmitter*>(source))
                    target = targetIndex(model, volume->mEmitterObject);
                else if (const auto* mesh = dynamic_cast<const NiPSysMeshEmitter*>(source);
                         mesh && !mesh->mEmitterMeshes.empty())
                    target = targetIndex(model, mesh->mEmitterMeshes.front());
                if (!node.mParticles)
                    node.mParticles = std::make_unique<std::vector<Render::Particle>>();
                Emitter emitter(system, *source, c);
                if (sequence)
                {
                    emitter.mStart = sequence->mStartTime;
                    emitter.mStop = sequence->mStopTime;
                    for (const auto& block : sequence->mControlledBlocks)
                    {
                        if (block.mController.empty() || block.mController.getPtr() != &c || block.mInterpolator.empty())
                            continue;
                        const auto* key = block.mInterpolator.getPtr();
                        if (const auto* rate = dynamic_cast<const NiFloatInterpolator*>(key))
                            emitter.mRateKeys.emplace(rate);
                        if (const auto* enabled = dynamic_cast<const NiBoolInterpolator*>(key))
                            emitter.mEnabled.emplace(enabled);
                    }
                }
                model.mControllers.push_back(
                    { index, ControllerTime(&c), true, std::move(emitter), target });
            }
        }
    }

    bool bindParticleSequence(SceneModel& model, const Nif::NIFFile& file, std::string_view name)
    {
        using namespace Nif;
        model.mControllers.clear();
        for (const auto& record : file.mRecords)
        {
            const auto* sequence = dynamic_cast<const NiControllerSequence*>(record.get());
            if (!sequence || sequence->mName != name)
                continue;
            std::unordered_set<const NiPSysEmitterCtlr*> seen;
            for (const auto& block : sequence->mControlledBlocks)
            {
                if (block.mController.empty())
                    continue;
                const auto* ctrl = dynamic_cast<const NiPSysEmitterCtlr*>(block.mController.getPtr());
                if (!ctrl || ctrl->mTarget.empty() || !seen.insert(ctrl).second)
                    continue;
                const auto* system = dynamic_cast<const NiParticleSystem*>(ctrl->mTarget.getPtr());
                if (!system)
                    continue;
                for (size_t i = 0; i < model.mScene.mNodes.size(); ++i)
                    if (model.mScene.mNodes[i].mId == std::uint64_t(system->mRecordIndex) + 1)
                        addEmitter(model, i, *system, *ctrl, sequence);
            }
            break;
        }
        return !model.mControllers.empty();
    }

    bool addControllers(SceneModel& model, size_t index, const Nif::NiObjectNET& object, bool autoplay,
        ImageManager& images, bool unlit, bool mapped)
    {
        using namespace Nif;
        auto& node = model.mScene.mNodes[index];
        std::unordered_set<const NiTimeController*> seen;
        for (auto link = object.mController; !link.empty(); link = link->mNext)
        {
            if (!seen.insert(link.getPtr()).second)
                return false;
            if (!link->isActive() || (autoplay && managed(link.get())))
                continue;
            model.mDuration = std::max(model.mDuration, ControllerTime(link.getPtr()).getMaximum());
            const auto add = [&](auto sample, size_t target = Render::NoParent) {
                model.mControllers.push_back(
                    { index, ControllerTime(link.getPtr()), autoplay, std::move(sample), target });
            };
            switch (link->mRecordType)
            {
                case RC_NiPSysEmitterCtlr:
                {
                    const auto* system = dynamic_cast<const NiParticleSystem*>(&object);
                    if (!system)
                        return false;
                    const auto& c = static_cast<const NiPSysEmitterCtlr&>(link.get());
                    addEmitter(model, index, *system, c, nullptr);
                    break;
                }
                case RC_NiPSysUpdateCtlr:
                case RC_NiPSysResetOnLoopCtlr:
                    // The emitter update owns the lifetime and reuses the controller clock.
                    break;
                case RC_BSKeyframeController:
                case RC_NiKeyframeController:
                {
                    const auto* key = static_cast<const NiKeyframeController*>(link.getPtr());
                    if (key->mInterpolator.empty() || key->mInterpolator->mRecordType == RC_NiTransformInterpolator
                        || key->mInterpolator->mRecordType == RC_NiPathInterpolator)
                        model.mTracks.push_back({ index, AnimationTrack(key), autoplay });
                    break;
                }
                case RC_NiVisController:
                {
                    const auto& c = static_cast<const NiVisController&>(link.get());
                    BoolInterpolator keys;
                    if (!c.mInterpolator.empty() && c.mInterpolator->mRecordType == RC_NiBoolInterpolator)
                        keys = static_cast<const NiBoolInterpolator*>(c.mInterpolator.getPtr());
                    auto steps = c.mData.empty() ? nullptr : c.mData->mKeys;
                    if (keys.empty() && (!steps || steps->empty()))
                        break;
                    add([keys, steps](Node& n, float t, double, const auto&) {
                        bool visible = true;
                        if (!keys.empty())
                            visible = keys.interpKey(t);
                        else if (steps && !steps->empty())
                        {
                            auto it = std::upper_bound(steps->begin(), steps->end(), t,
                                [](float value, const auto& step) { return value < step.first; });
                            visible = (it == steps->begin() ? it : std::prev(it))->second;
                        }
                        n.mMask = visible ? ~0u : 0;
                    });
                    break;
                }
                case RC_NiUVController:
                {
                    const auto& c = static_cast<const NiUVController&>(link.get());
                    if (c.mData.empty())
                        break;
                    std::array<FloatInterpolator, 4> keys;
                    for (size_t i = 0; i < keys.size(); ++i)
                        keys[i] = FloatInterpolator(c.mData->mKeyList[i], i < 2 ? 0.f : 1.f);
                    if (!node.mSurface)
                        node.mSurface = std::make_unique<Render::Surface>();
                    node.mSurface->mUV = glm::mat4(1.f);
                    add([keys](Node& n, float t, double, const auto&) {
                        glm::mat4 uv(1.f);
                        uv[0][0] = keys[2].interpKey(t);
                        uv[1][1] = keys[3].interpKey(t);
                        uv[3][0] = .5f * (1 - uv[0][0]) - keys[0].interpKey(t);
                        uv[3][1] = .5f * (1 - uv[1][1]) + keys[1].interpKey(t);
                        n.mSurface->mUV = uv;
                    });
                    break;
                }
                case RC_NiAlphaController:
                {
                    const auto& c = static_cast<const NiAlphaController&>(link.get());
                    if (!node.mSurface || !node.mSurface->mColors)
                        break;
                    node.mSurface->mColors->mDynamic = true;
                    add([keys = scalar(c)](Node& n, float t, double, const auto&) {
                        n.mSurface->mColors->mDiffuse.a = keys.interpKey(t);
                    });
                    break;
                }
                case RC_NiMaterialColorController:
                {
                    const auto& c = static_cast<const NiMaterialColorController&>(link.get());
                    if (!node.mSurface || !node.mSurface->mColors)
                        break;
                    Vec3Interpolator keys;
                    if (!c.mInterpolator.empty() && c.mInterpolator->mRecordType == RC_NiPoint3Interpolator)
                        keys = static_cast<const NiPoint3Interpolator*>(c.mInterpolator.getPtr());
                    else if (!c.mData.empty())
                        keys = Vec3Interpolator(c.mData->mKeyList, Misc::Vec3f(1, 1, 1));
                    else
                        break;
                    node.mSurface->mColors->mDynamic = true;
                    using Target = NiMaterialColorController::TargetColor;
                    if ((mapped && c.mTargetColor != Target::Emissive)
                        || (unlit && (c.mTargetColor == Target::Ambient || c.mTargetColor == Target::Diffuse)))
                        break;
                    add([keys, target = c.mTargetColor](Node& n, float t, double, const auto&) {
                        using Color = NiMaterialColorController::TargetColor;
                        auto& m = *n.mSurface->mColors;
                        auto& channel = target == Color::Diffuse ? m.mDiffuse
                            : target == Color::Emissive          ? m.mEmission
                            : target == Color::Specular          ? m.mSpecular
                                                                 : m.mAmbient;
                        channel = glm::vec4(Misc::Convert::toGlm(keys.interpKey(t)), channel.w);
                    });
                    break;
                }
                case RC_NiTextureTransformController:
                {
                    const auto& c = static_cast<const NiTextureTransformController&>(link.get());
                    if (!node.mSurface || c.mTransformMember > 4
                        || (!c.mInterpolator.empty() && c.mInterpolator->mRecordType != RC_NiFloatInterpolator))
                        break;
                    node.mSurface->mUV = glm::mat4(1.f);
                    add([member = c.mTransformMember,
                            keys = scalar(c, c.mTransformMember == 3 || c.mTransformMember == 4 ? 1.f : 0.f)](
                            Node& n, float t, double, const auto&) {
                        auto& uv = *n.mSurface->mUV;
                        const float v = keys.interpKey(t);
                        if (member < 2)
                            uv[3][member] = member == 0 ? -v : v;
                        else if (member == 2)
                        {
                            const auto offset = uv[3];
                            uv = glm::rotate(glm::mat4(1.f), v, glm::vec3(0, 0, 1));
                            uv[3] = offset;
                        }
                        else
                            uv[member - 3][member - 3] = v;
                    });
                    break;
                }
                case RC_NiFlipController:
                {
                    const auto& c = static_cast<const NiFlipController&>(link.get());
                    std::vector<Render::TexturePtr> textures;
                    for (const auto& source : c.mSources)
                        if (!source.empty() && !source->mFile.empty())
                            textures.push_back(images.getImage(Misc::ResourceHelpers::correctTexturePath(
                                VFS::Path::Normalized(source->mFile), *images.getVFS())));
                    if (textures.empty() || !node.mSurface)
                        break;
                    FloatInterpolator keys;
                    if (!c.mInterpolator.empty() && c.mInterpolator->mRecordType == RC_NiFloatInterpolator)
                        keys = static_cast<const NiFloatInterpolator*>(c.mInterpolator.getPtr());
                    node.mSurface->mBaseFrames
                        = std::make_shared<const std::vector<Render::TexturePtr>>(std::move(textures));
                    node.mSurface->mBase = node.mSurface->mBaseFrames->front();
                    add([keys, delta = c.mDelta](Node& n, float t, double, const auto&) {
                        const auto& frames = *n.mSurface->mBaseFrames;
                        const float frame = delta ? t / delta : keys.interpKey(t);
                        if (std::isfinite(frame))
                            n.mSurface->mBase = frames[static_cast<size_t>(
                                std::fmod(std::max(frame, 0.f), static_cast<float>(frames.size())))];
                    });
                    break;
                }
                case RC_NiPathController:
                {
                    const auto& c = static_cast<const NiPathController&>(link.get());
                    if (c.mPathData.empty() || c.mPercentData.empty())
                        break;
                    add([path = PathSampler(c)](Node& n, float t, double, const auto&) {
                        if (!n.mLocal)
                            n.mLocal = glm::dmat4(1.);
                        const auto value = path.sample(t);
                        auto& local = *n.mLocal;
                        if (value.mRotation)
                        {
                            const auto rotation = glm::mat3_cast(*value.mRotation);
                            for (int axis = 0; axis < 3; ++axis)
                                local[axis] = glm::dvec4(rotation[axis] * glm::length(glm::dvec3(local[axis])), 0);
                        }
                        if (value.mTranslation)
                            local[3] = glm::dvec4(*value.mTranslation, 1.);
                    });
                    break;
                }
                case RC_NiLookAtController:
                {
                    const auto& c = static_cast<const NiLookAtController&>(link.get());
                    const auto target = targetIndex(model, c.mLookAt);
                    if (target == Render::NoParent)
                        break;
                    add(
                        [flags = c.mLookAtFlags](Node& n, float, double, const glm::dmat4& relative) {
                            auto& local = *n.mLocal;
                            glm::dvec3 forward = glm::dmat3(local) * glm::dvec3(relative[3]);
                            if (!(flags & NiLookAtController::Flag_Flip))
                                forward = -forward;
                            auto left = glm::cross(glm::dvec3(0, 0, 1), forward);
                            if (glm::length(left) < 1e-6)
                                return;
                            forward = glm::normalize(forward);
                            left = glm::normalize(left);
                            auto up = glm::cross(forward, left);
                            glm::dmat3 axes(forward, left, up);
                            if (flags & NiLookAtController::Flag_LookZAxis)
                                axes = glm::dmat3(left, up, forward);
                            else if (flags & NiLookAtController::Flag_LookYAxis)
                                axes = glm::dmat3(-left, forward, up);
                            for (int i = 0; i < 3; ++i)
                                local[i] = glm::dvec4(axes[i] * glm::length(glm::dvec3(local[i])), 0.);
                        },
                        target);
                    break;
                }
                case RC_NiRollController:
                    add([speed = scalar(static_cast<const NiRollController&>(link.get())), last = 0.](
                            Node& n, float t, double now, const auto&) mutable {
                        n.mLocal = glm::rotate(*n.mLocal, speed.interpKey(t) * (now - last) * 60., glm::dvec3(0, 0, 1));
                        last = now;
                    });
                    break;
                case RC_NiBSPArrayController:
                case RC_NiParticleSystemController:
                {
                    const auto& c = static_cast<const NiParticleSystemController&>(link.get());
                    const auto* particles = dynamic_cast<const NiParticles*>(&object);
                    if (!particles)
                        return false;
                    const auto target = targetIndex(model, c.mEmitter);
                    node.mParticles = std::make_unique<std::vector<Render::Particle>>();
                    add(Emitter(c,
                            particles->mData.empty() ? nullptr
                                                     : dynamic_cast<const NiParticlesData*>(particles->mData.getPtr())),
                        target);
                    break;
                }
                case RC_NiGeomMorpherController: // Imported together with its vertex streams.
                case RC_NiControllerManager: // Sequence routing metadata, not autonomous frame tracks.
                case RC_NiMultiTargetTransformController:
                case RC_NiBoneLODController:
                case RC_bhkBlendController:
                    break;
                default:
                    if (dynamic_cast<const NiPSysModifierCtlr*>(link.getPtr()))
                        break; // Non-emission overrides use the modifier's authored default.
                    return false;
            }
        }
        return true;
    }
}
