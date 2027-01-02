#include "replicaactorrenderer.hpp"

#include "../mwluav2/classes/services/cameraservice.hpp"
#include "actorappearance.hpp"
#include "../mwluav2/classes/animator.hpp"
#include <components/lua/binding.hpp>
#include <components/luav2/movementtypes.hpp>
#include <components/luav2/replicacell.hpp>
#include <components/render/scenesource.hpp>
#include <components/debug/debuglog.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/resource/niffilemanager.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/resource/scenecontrollers.hpp>
#include <components/resource/scenemanager.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <numbers>
namespace MWRender
{
    using namespace Replica;
    using namespace LuaUtil::Binding;
    struct ReplicaActorRenderer::Impl
    {
        struct Actors final : Render::SceneSource
        {
            Render::Hierarchy mScene;
            const Render::Hierarchy& sample(Render::FrameTime) override { return mScene; }
        };

        std::shared_ptr<Actors> mSource = std::make_shared<Actors>();
        Render::Hierarchy& mParent = mSource->mScene;
        struct Effect
        {
            std::string mSequence;
            std::shared_ptr<Resource::SceneModel> mModel;
            std::vector<size_t> mSprites;
            std::vector<glm::dmat4> mTransforms;
            float mTime = 0;
        };

        Resource::ResourceSystem& mResources;
        std::map<unsigned, Effect> mEffects;
        ActorAppearance mAppearance;
        ActorAnimator mAnimator;
        size_t mPreviewLight = Render::NoParent;
        double mUpdateDistance = 0;
        float mUpdateInterval = 0;
        glm::dvec3 mViewOffset{};
        float mLower = 0;
        float mViewScale = 1;
        std::vector<std::string> mAppearanceKeys;
        std::vector<std::string> mRebuildKeys;
        double mSnapDistance = 0;
        double mLookDistance = 0, mLookHeight = 0;
        std::map<std::string, Actor> mActors;

        Impl(lua_State* lua, Resource::ResourceSystem& resources, float blendSeconds)
            : mResources(resources)
            , mAppearance(lua, resources, mParent)
            , mAnimator(lua, mParent, blendSeconds)
        {
        }
    };

    std::shared_ptr<Render::SceneSource> ReplicaActorRenderer::source() const
    {
        return mImpl->mSource;
    }

    ReplicaActorRenderer::ReplicaActorRenderer(
        lua_State* lua, std::string_view policy, Resource::ResourceSystem& resources)
    {
        StackGuard guard(lua);
        loadText(lua, policy, "actor presentation");
        call(lua, 0, 1);

        const auto positive = [&](const char* key) {
            lua_rawgetfield(lua, -1, key);
            const float value = static_cast<float>(checkNumber(lua, -1));
            lua_pop(lua, 1);
            if (!std::isfinite(value) || value <= 0)
                throw std::invalid_argument(std::string("Invalid actor motion parameter: ") + key);
            return value;
        };
        mImpl = std::make_unique<Impl>(lua, resources, positive("BlendSeconds"));
        const auto offset = weights(lua, "ViewOffset");
        if (offset.size() != 3)
            throw std::invalid_argument("Expected a view model offset");
        mImpl->mViewOffset = { offset[0], offset[1], offset[2] };
        mImpl->mLower = positive("ViewLower");
        mImpl->mViewScale = positive("ViewScale");
        const auto keys = [&](const char* name, std::vector<std::string>& result) {
            lua_rawgetfield(lua, -1, name);
            if (!lua_isnil(lua, -1))
            {
                for (int i = 1; i <= lua_objlen(lua, -1); ++i)
                {
                    lua_rawgeti(lua, -1, i);
                    result.emplace_back(checkString(lua, -1));
                    lua_pop(lua, 1);
                }
            }
            lua_pop(lua, 1);
        };
        keys("AppearanceKeys", mImpl->mAppearanceKeys);
        keys("RebuildKeys", mImpl->mRebuildKeys);
        mImpl->mSnapDistance = positive("SnapDistance");
        lua_rawgetfield(lua, -1, "LookDistance");
        const bool tracks = lua_isnumber(lua, -1);
        lua_pop(lua, 1);
        if (tracks)
        {
            mImpl->mLookDistance = positive("LookDistance");
            mImpl->mLookHeight = positive("LookHeight");
        }
        mImpl->mUpdateDistance = positive("UpdateDistance");
        mImpl->mUpdateInterval = positive("UpdateInterval");
    }

    ReplicaActorRenderer::~ReplicaActorRenderer() = default;

    void ReplicaActorRenderer::clearEffects()
    {
        while (!mImpl->mEffects.empty())
            updateEffect(mImpl->mEffects.begin()->first, {}, {}, glm::dmat4(1.), 0);
    }

    void ReplicaActorRenderer::updateEffect(unsigned id, std::string_view mesh, std::string_view sequence,
        const glm::dmat4& placement, float elapsed)
    {
        auto& view = *mImpl;
        if (auto it = view.mEffects.find(id); it != view.mEffects.end()
            && (sequence != it->second.mSequence || elapsed < it->second.mTime))
        {
            for (auto index : it->second.mSprites)
            {
                std::erase(view.mParent.mRoots, index);
                view.mAppearance.release(index);
            }
            view.mEffects.erase(it);
        }
        if (sequence.empty())
            return;
        auto [it, inserted] = view.mEffects.try_emplace(id);
        auto& effect = it->second;
        if (inserted)
        {
            effect.mSequence = sequence;
            try
            {
                const auto path = Misc::ResourceHelpers::correctMeshPath(VFS::Path::Normalized(mesh));
                const auto file = view.mResources.getNifFileManager()->get(path);
                auto model = view.mResources.getSceneManager()->getInstance(path);
                if (!Resource::bindParticleSequence(*model, *file, sequence))
                    return;
                effect.mTransforms.resize(model->mScene.mNodes.size(), glm::dmat4(1.));
                model->mScene.traverse([&](size_t index, Render::ScenePath pathNodes, const glm::dmat4& matrix) {
                    effect.mTransforms[index] = matrix;
                    if (model->mScene.mNodes[index].mParticles)
                        model->mScene.mNodes[index].mSurface
                            = std::make_unique<Render::Surface>(Render::resolveSurface(pathNodes));
                });
                for (const auto& channel : model->mControllers)
                {
                    const auto index = view.mAppearance.allocate();
                    effect.mSprites.push_back(index);
                    view.mParent.mRoots.push_back(index);
                    auto& sprite = view.mParent.mNodes[index];
                    sprite.mSurface = std::move(model->mScene.mNodes[channel.mIndex].mSurface);
                    sprite.mParticles = std::make_unique<std::vector<Render::Particle>>();
                }
                effect.mModel = std::move(model);
            }
            catch (const std::exception& error)
            {
                Log(Debug::Warning) << "Failed to bind effect " << mesh << ": " << error.what();
            }
        }
        if (!effect.mModel)
            return;

        // Reconstruct short bursts for peers arriving partway through a sequence.
        auto& model = *effect.mModel;
        for (size_t i = 0; i < model.mControllers.size(); ++i)
        {
            auto& channel = model.mControllers[i];
            auto& node = model.mScene.mNodes[channel.mIndex];
            auto& sprite = view.mParent.mNodes[effect.mSprites[i]];
            const auto& origin = effect.mTransforms[channel.mIndex];
            sprite.mLocal = placement * origin;
            const auto relative = channel.mTarget != Render::NoParent && glm::determinant(origin) != 0.
                ? glm::inverse(origin) * effect.mTransforms[channel.mTarget] : glm::dmat4(1.);
            for (float t = effect.mTime; t < elapsed; t += 1.f / 30)
                channel.mSample(node, t, t, relative);
            channel.mSample(node, elapsed, elapsed, relative);
            sprite.mParticles->swap(*node.mParticles);
        }
        effect.mTime = elapsed;
    }

    bool ReplicaActorRenderer::getPosition(const std::string& id, glm::dvec3& feet) const
    {
        const auto it = mImpl->mActors.find(id);
        if (it == mImpl->mActors.end() || !it->second.mMotion.mReady)
            return false;
        feet = it->second.mMotion.mFeet;
        return true;
    }

    void ReplicaActorRenderer::update(lua_State* lua, const LuaV2::World& replica,
        std::span<const LuaV2::ReplicaCell> cells, std::string_view local, float dt, double snapshotInterval,
        const glm::dmat4& camera, glm::dvec3 feet, double yaw, const LuaV2::Movement& movement, bool showBody,
        bool grounded, float verticalVelocity,
        std::string_view focus, float pausedElapsed, float focusBlend)
    {
        auto& view = *mImpl;
        const auto* preview = LuaV2::CameraService::preview(lua);
        // A camera-relative light belongs to this client view, independent of outfit rebuilds.
        if (preview && preview->mLight)
        {
            if (view.mPreviewLight == Render::NoParent)
            {
                view.mPreviewLight = view.mAppearance.allocate();
                view.mParent.mRoots.push_back(view.mPreviewLight);
            }
            const auto& light = *preview->mLight;
            auto& node = view.mParent.mNodes[view.mPreviewLight];
            node.mLocal = glm::translate(camera, glm::dvec3(light.mOffset));
            node.mLight = Render::PointLight{ glm::vec4(light.mColor, 1.f), light.mRadius };
        }
        else if (view.mPreviewLight != Render::NoParent)
        {
            std::erase(view.mParent.mRoots, view.mPreviewLight);
            view.mAppearance.release(view.mPreviewLight);
            view.mPreviewLight = Render::NoParent;
        }
        const auto release = [&](const Actor& actor) {
            for (const auto& part : actor.mParts)
                view.mAppearance.release(part.mNode);
            std::erase(view.mParent.mRoots, actor.mRoot);
            view.mAppearance.release(actor.mRoot);
        };

        const auto player = replica.find(local);
        std::set<std::string_view> visible;
        for (const auto& [id, node] : replica.actors())
        {
            const auto& state = node->mState;
            const auto* cell = LuaV2::ReplicaCell::forActor(cells, state);
            if (!cell)
                continue;
            const double water = cell->mWaterLevel;
            const auto ref = state.mAttributes.find("ReferenceId");
            const auto* key = ref == state.mAttributes.end() ? nullptr : std::get_if<std::string>(&ref->second);
            if (!key && state.mKind != LuaV2::Kind::Actor)
                continue;
            if (!focus.empty() && id == local)
                continue;
            const bool focused = id == focus;
            const bool portrait = id == local && preview;
            const bool firstPerson = id == local && !portrait && !showBody;
            const auto& attributes = portrait ? preview->mAttributes : state.mAttributes;
            const auto flag = [&](std::string_view name) {
                const auto it = attributes.find(name);
                return it != attributes.end() && it->second == LuaV2::Value(true);
            };
            const auto stanceIt = attributes.find("Stance");
            const auto* remote = stanceIt == attributes.end() ? nullptr : std::get_if<std::string>(&stanceIt->second);
            const std::string_view stance = id == local
                ? (!portrait && movement.mStance == LuaV2::Stance::Weapon ? "Weapon" : "Nothing")
                : (remote ? std::string_view(*remote) : "Nothing");
            if (firstPerson && stance == "Nothing")
            {
                const auto it = view.mActors.find(id);
                if (it == view.mActors.end() || !it->second.mFirstPerson || it->second.mRaise <= 0)
                    continue;
            }
            visible.insert(id);
            auto [it, added] = view.mActors.try_emplace(id);
            auto& actor = it->second;
            const auto motion = attributes.find("IdleMotion");
            const auto* path = motion == attributes.end() ? nullptr : std::get_if<std::string>(&motion->second);
            const auto request = attributes.find("IdleRequest");
            const auto* serial = request == attributes.end() ? nullptr : std::get_if<double>(&request->second);
            if (!path || portrait)
                actor.mIdleMotion.clear();
            else if (!serial || actor.mIdleRequest != *serial)
            {
                actor.mIdleMotion = *path;
                actor.mIdleRequest = serial ? *serial : 0;
            }
            // Replicated motion and vitals must not invalidate a player's skinned outfit.
            const auto changed = [&](const std::string& name) {
                const auto before = actor.mAppearance.find(name);
                const auto after = attributes.find(name);
                if (before == actor.mAppearance.end())
                    return after != attributes.end();
                return after == attributes.end() || before->second != after->second;
            };
            static const Slots empty;
            const auto gear = replica.find("equipment:" + id);
            const auto& slots = gear ? gear->mState.mSlots : empty;
            // Reusing an ID after despawn must not reuse the old actor's pose or outfit.
            const bool replaced = actor.mLifetime.lock() != node || actor.mRecord != state.mRecord;
            const bool reset = replaced || actor.mFirstPerson != firstPerson || actor.mPreview != portrait
                || std::any_of(view.mRebuildKeys.begin(), view.mRebuildKeys.end(), changed);
            if (added || reset || actor.mSlots != slots
                || std::any_of(view.mAppearanceKeys.begin(), view.mAppearanceKeys.end(), changed))
            {
                if (!added && reset)
                {
                    const float time = replaced ? 0.f : actor.mTime;
                    release(actor);
                    actor = {};
                    actor.mTime = time;
                }
                actor.mLifetime = node;
                actor.mRecord = state.mRecord;
                actor.mFirstPerson = firstPerson;
                actor.mPreview = portrait;
                actor.mSlots = slots;
                actor.mAppearance = attributes;
                auto record = std::string_view(state.mRecord);
                if (record.starts_with("record:"))
                    record.remove_prefix(7);

                view.mAppearance.build(lua, actor, replica, id, record, key ? *key : "Player", attributes);
            }
            if (portrait)
            {
                const auto placement = glm::translate(
                    camera, glm::dvec3(preview->mRight, preview->mForward, preview->mHeight * actor.mScale.z));
                view.mParent.mNodes[actor.mRoot].mLocal = glm::scale(
                    glm::rotate(placement, preview->mYaw + preview->mOrbit, glm::dvec3(0, 0, 1)), actor.mScale);
                view.mAnimator.pose(lua, actor, {}, dt, false, "Nothing", false);
                continue;
            }
            actor.mRadius = state.mBounds.mRadius;
            actor.mDown = flag("Dead") || flag("KnockedDown");
            const auto attack = attributes.find("AttackSequence");
            const auto* sequence = attack == attributes.end() ? nullptr : std::get_if<double>(&attack->second);
            if (sequence && *sequence != actor.mAttackSequence)
            {
                // Do not replay a historical swing on spawn, restore or view changes.
                actor.mSwing = !added && !reset;
                actor.mAttackSequence = *sequence;
            }
            const bool running = id == local ? movement.mRun && !movement.mSneak : flag("Running");
            const bool blocking = id == local ? movement.mBlocking : flag("Blocking");
            const auto& p = state.mPosition;
            const auto previous = actor.mMotion.mFeet;
            auto step = actor.mMotion.advance(id == local ? feet : glm::dvec3(p.mX, p.mY, p.mZ),
                id == local ? yaw : state.mRotation.mZ, state.mTravelSequence, dt,
                id == local ? std::max(double(dt), 1e-8) : snapshotInterval, view.mSnapDistance);
            if (firstPerson)
            {
                view.mAnimator.pose(lua, actor, step, dt, running, stance, blocking, movement.mSneak, grounded,
                    verticalVelocity, water - feet.z);
                auto offset = view.mViewOffset * actor.mScale;
                offset.z -= (1 - actor.mRaise) * view.mLower;
                const auto scaled = glm::scale(camera, glm::dvec3(view.mViewScale));
                view.mParent.mNodes[actor.mRoot].mLocal = glm::scale(glm::translate(scaled, offset), actor.mScale);
                continue;
            }
            // Face the local listener without changing replicated rotation or locomotion.
            double facing = actor.mMotion.mYaw;
            if (focused)
            {
                const auto delta = feet - actor.mMotion.mFeet;
                const auto turn = std::remainder(std::atan2(delta.x, delta.y) - facing, 2 * std::numbers::pi);
                facing += focusBlend * turn;
            }
            const auto placement = glm::translate(glm::dmat4(1.), actor.mMotion.mFeet);
            view.mParent.mNodes[actor.mRoot].mLocal
                = glm::scale(glm::rotate(placement, -facing, glm::dvec3(0, 0, 1)), actor.mScale);
            const auto displacement = actor.mMotion.mFeet - previous;
            const double heading = actor.mMotion.mYaw;
            if (!step.mReset && step.mDistance > 0)
            {
                actor.mForward = displacement.y * std::cos(heading) + displacement.x * std::sin(heading);
                actor.mRight = displacement.x * std::cos(heading) - displacement.y * std::sin(heading);
            }
            // Keep placement frame-accurate even when a distant skeleton is sampled less often.
            actor.mElapsed += focused ? dt + pausedElapsed : dt;
            actor.mDistance += step.mDistance;
            actor.mRotation += step.mTurn;
            if (!step.mReset && !focused && id != local && actor.mElapsed < view.mUpdateInterval
                && glm::distance(actor.mMotion.mFeet, feet) > view.mUpdateDistance)
                continue;
            step.mDistance = std::exchange(actor.mDistance, 0.);
            step.mTurn = std::exchange(actor.mRotation, 0.);
            const float elapsed = std::exchange(actor.mElapsed, 0.f);
            const auto* face = LuaV2::facePose(lua, node);
            actor.mLookAt = face ? face->mTarget : std::nullopt;
            if (!face && !preview && id != local && player && state.mParent == player->mState.mParent
                && actor.mHead != Render::NoParent && view.mLookDistance > 0)
            {
                const auto offset = feet - actor.mMotion.mFeet;
                const double forward = std::sin(actor.mMotion.mYaw) * offset.x + std::cos(actor.mMotion.mYaw) * offset.y;
                if (forward > 0 && glm::length(offset) < view.mLookDistance)
                    actor.mLookAt = feet + glm::dvec3(0, 0, view.mLookHeight);
            }
            if (actor.mDown)
                actor.mLookAt.reset();
            if (face && !actor.mDown)
                view.mAppearance.animateFace(actor, face->mLip, face->mSeconds, face->mExpression,
                    face->mStrength, elapsed);
            else if (actor.mSpeaking)
                view.mAppearance.animateFace(actor, {}, 0, {}, 0, elapsed);
            view.mAnimator.pose(lua, actor, step, elapsed, running, stance, blocking,
                id == local ? movement.mSneak : flag("Sneaking"), id == local ? grounded : state.mGrounded,
                id == local ? verticalVelocity : state.mInertia.mZ, water - actor.mMotion.mFeet.z, state.mRigidBodies);
        }
        std::erase_if(view.mActors, [&](const auto& entry) {
            if (visible.contains(entry.first))
                return false;
            release(entry.second);
            return true;
        });
    }
}
