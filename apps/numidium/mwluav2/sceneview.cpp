#include "sceneview.hpp"

#include "../mwbase/environment.hpp"
#include "../mwbase/inputmanager.hpp"
#include "../mwbase/soundmanager.hpp"
#include "../mwbase/windowmanager.hpp"
#include "../mwrender/interioractors.hpp"
#include "../mwrender/interiorscene.hpp"
#include "../mwworld/ptr.hpp"
#include "client.hpp"

#include <components/debug/debuglog.hpp>
#include <components/esmloader/cellcollision.hpp>
#include <components/esmloader/interior.hpp>
#include <components/esmloader/worldcontent.hpp>
#include <components/luav2/sessionrules.hpp>
#include <components/misc/convert.hpp>
#include <components/network/movementtick.hpp>
#include <components/network/prediction.hpp>
#include <components/network/session.hpp>
#include <components/resource/resourcesystem.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace LuaV2
{
    namespace
    {
        struct Presentation
        {
            Render::Perspective mProjection{};
            std::string mNormalMapPattern;
            LuaUtil::Binding::RegistryRef mCamera;
        };

        Presentation loadPresentation(lua_State* lua, World& replica)
        {
            using namespace LuaUtil::Binding;
            StackGuard guard(lua);
            const auto* rules = sessionRules(replica.mRecords);
            if (!rules)
                throw std::runtime_error("Missing session presentation rules");
            rules->pushFunction(lua, "Presentation");
            call(lua, 0, 2);
            if (!lua_isfunction(lua, -1))
                throw std::invalid_argument("Expected camera policy");
            Presentation result;
            result.mCamera = RegistryRef(lua, -1);
            lua_pop(lua, 1);
            if (!lua_istable(lua, -1))
                throw std::invalid_argument("Expected presentation settings");
            const auto read = [&](const char* name) {
                lua_rawgetfield(lua, -1, name);
                const auto value = static_cast<float>(checkNumber(lua, -1));
                lua_pop(lua, 1);
                if (!std::isfinite(value) || value <= 0)
                    throw std::invalid_argument("Invalid projection setting: " + std::string(name));
                return value;
            };
            auto& projection = result.mProjection;
            projection.mVerticalFovDegrees = read("VerticalFieldOfView");
            projection.mNear = read("NearClip");
            projection.mFar = read("FarClip");
            if (projection.mVerticalFovDegrees >= 180 || projection.mFar <= projection.mNear)
                throw std::invalid_argument("Invalid camera frustum");
            lua_rawgetfield(lua, -1, "NormalMapPattern");
            result.mNormalMapPattern = checkString(lua, -1);
            return result;
        }

        Physics::Transform pose(const ESM::Position& position)
        {
            const auto rotation = Misc::Convert::makeOsgQuat(position);
            return { { position.pos[0], position.pos[1], position.pos[2] },
                { static_cast<float>(rotation.x()), static_cast<float>(rotation.y()), static_cast<float>(rotation.z()),
                    static_cast<float>(rotation.w()) } };
        }

        struct Placement
        {
            Physics::Transform mInitial;
            std::optional<Physics::Transform> mOpen;
            std::optional<Physics::KinematicMotion> mMotion;
            double mElapsed = 0;
            bool mEnabled = true;
            float mProgress = 0;
            std::optional<std::uint32_t> mRevision;
            std::vector<Physics::RigidState> mPrevious;
            float mBlend = 1;
        };
    }

    struct SceneView::Impl
    {
        Network::Session& mSession;
        unsigned mId;
        std::shared_ptr<World> mReplica;
        std::string mActor;
        std::string mCell;
        MovementService mRules;
        std::unique_ptr<Physics::Scene> mQueries;
        std::unique_ptr<MWRender::InteriorScene> mScene;
        std::unique_ptr<MWRender::InteriorActors> mActors;
        std::map<std::uint32_t, Placement> mPlacements;
        Presentation mPresentation;
        Runtime& mRuntime;
        ControlState mInput;
        Point mFeet;
        float mEyes = 0;
        float mYaw = 0;
        float mPitch = 0;
        float mElapsed = 0;
        std::optional<Network::Prediction> mPrediction;
        Network::ActorState mAccepted{};
        std::optional<Movement> mScripted;

        void camera()
        {
            using namespace LuaUtil::Binding;
            mRuntime.withState([&](lua_State* lua) {
                StackGuard guard(lua);
                mPresentation.mCamera.push(lua);
                lua_pushnumber(lua, mInput.mYaw);
                lua_pushnumber(lua, mInput.mPitch);
                call(lua, 2, 3);
                mEyes = static_cast<float>(checkNumber(lua, -3));
                mYaw = static_cast<float>(checkNumber(lua, -2));
                mPitch = static_cast<float>(checkNumber(lua, -1));
                if (!(mEyes > 0 && mEyes <= mReplica->mCharacterSettings.mHeight) || !std::isfinite(mYaw)
                    || !std::isfinite(mPitch))
                    throw std::invalid_argument("Invalid camera pose");
            });
        }

        Impl(Network::Session& session, unsigned id, Runtime& runtime)
            : mSession(session)
            , mId(id)
            , mReplica(session.connectedClient().world())
            , mActor("actor:" + std::to_string(session.assignment().value().mActor))
            , mRuntime(runtime)
        {
        }

        bool waiting() const
        {
            if (!mSession.enteringWorld())
                return true;
            const auto& connection = mSession.connectedClient();
            const auto actor = mReplica->find(mActor);
            return connection.travelPending() || !actor || !mReplica->mActiveCells.contains(actor->mState.mParent);
        }

        bool arrived() const
        {
            const auto& state = mReplica->find(mActor)->mState;
            return mCell != state.mParent || mAccepted.mTravelSequence != state.mTravelSequence;
        }

        void resetMovement(const ObjectState& state)
        {
            accept(state);
            mInput.mCurrentSpeed = 0;
            mScripted.reset();
            const auto localId = mSession.assignment()->mActor;
            mAccepted = mSession.connectedClient().actors().at(localId);
            if (!mSession.isSinglePlayer())
                mPrediction.emplace(localId, mFeet, mAccepted.mInertia, mAccepted.mRecovery);
        }

        const ObjectState& actor() const
        {
            const auto object = mReplica->find(mActor);
            if (!object || (!mCell.empty() && object->mState.mParent != mCell))
                throw std::runtime_error("No admitted actor in the prepared scene");
            return object->mState;
        }

        void accept(const ObjectState& state)
        {
            mFeet = state.mPosition;
            mInput.mYaw = state.mRotation.mZ;
            mInput.mPitch = state.mRotation.mX;
            mInput.mGrounded = state.mGrounded;
        }

        void syncPlacements()
        {
            const auto dt = std::exchange(mElapsed, 0.f);
            if (mActors)
                mActors->update(*mReplica, mCell, mActor, dt);
            for (auto& [id, entry] : mPlacements)
            {
                const auto object = mReplica->find(std::to_string(id));
                const auto* state = object ? &object->mState : nullptr;
                bool enabled = !mReplica->mSuppressedPlacements.contains(id);
                if (state)
                {
                    const auto disabled = state->mAttributes.find("Disabled");
                    enabled = enabled && state->mParent == mCell
                        && (disabled == state->mAttributes.end() || disabled->second != Value(true));
                }
                float progress = 0;
                const bool tracked = mQueries->hasTrack(id);
                if ((entry.mOpen || tracked) && state)
                {
                    if (entry.mMotion != state->mMotion)
                    {
                        entry.mMotion = state->mMotion;
                        entry.mElapsed = 0;
                    }
                    else if (entry.mMotion && !entry.mMotion->mPaused)
                        entry.mElapsed += dt;
                    progress = entry.mMotion ? entry.mMotion->sample(entry.mElapsed) : (state->mOpen ? 1.f : 0.f);
                }
                const auto revision = state ? std::optional(state->mRevision) : std::nullopt;
                if (const auto it = mQueries->rigidPoses().find(id); it != mQueries->rigidPoses().end())
                {
                    if (entry.mEnabled != enabled)
                    {
                        entry.mEnabled = enabled;
                        mQueries->setEnabled(id, enabled);
                        mScene->update(id, enabled, entry.mInitial);
                        entry.mRevision.reset();
                    }
                    if (!enabled || !state || state->mRigidBodies.empty())
                        continue;
                    if (entry.mRevision != revision)
                    {
                        entry.mPrevious = it->second;
                        entry.mBlend = entry.mRevision ? 0.f : 1.f;
                        entry.mRevision = revision;
                    }
                    else if (entry.mBlend == 1)
                        continue;
                    entry.mBlend = std::min(1.f, entry.mBlend + dt * Network::replicationHz);
                    auto poses = state->mRigidBodies;
                    if (poses.size() != entry.mPrevious.size())
                        throw std::runtime_error("Mismatched rigid snapshot");
                    for (std::size_t i = 0; i < poses.size(); ++i)
                        poses[i].mPose = Physics::interpolate(entry.mPrevious[i].mPose, poses[i].mPose, entry.mBlend);
                    mQueries->setRigidPoses(id, poses);
                    if (!mQueries->articulated(id))
                        mScene->update(id, enabled, poses.front().mPose);
                    else
                        mScene->updateParts(id, poses);
                    continue;
                }
                if (entry.mEnabled == enabled && entry.mRevision == revision && entry.mProgress == progress)
                    continue;
                entry.mEnabled = enabled;
                entry.mRevision = revision;
                entry.mProgress = progress;
                auto transform = entry.mInitial;
                if (entry.mOpen)
                    transform = Physics::interpolate(entry.mInitial, *entry.mOpen, progress);
                else if (state)
                {
                    const auto& p = state->mPosition;
                    const auto& r = state->mRotation;
                    transform = pose({ { p.mX, p.mY, p.mZ }, { r.mX, r.mY, r.mZ } });
                }
                mScene->update(id, enabled, transform);
                mQueries->setEnabled(id, enabled);
                if (tracked)
                    mScene->updateParts(id, mQueries->setProgress(id, progress));
                else
                    mQueries->setTransform(id, transform);
            }
        }
    };

    SceneView::SceneView(osgViewer::Viewer& viewer, Network::Session& session, Client& client, unsigned id)
        : mImpl(std::make_unique<Impl>(session, id, client.runtime()))
    {
        auto& view = *mImpl;
        const auto& actor = view.actor();
        view.mCell = actor.mParent;
        const auto cell = view.mReplica->find(view.mCell);
        if (!cell || cell->mState.mKind != Kind::Cell || cell->mState.mName.empty())
            throw std::runtime_error("Missing assigned scene");
        auto& resources = *MWBase::Environment::get().getResourceSystem();
        const auto& name = cell->mState.mName;
        const auto& local = session.localContent();
        std::optional<EsmLoader::CellContent> loaded;
        if (!local || local->mCellName != name)
        {
            loaded = local ? local->readCell(name) : EsmLoader::loadWorldContent(session.content(), name);
            EsmLoader::loadCollision(*loaded, *resources.getVFS());
        }
        const EsmLoader::CellContent& content = loaded ? *loaded : static_cast<const EsmLoader::CellContent&>(*local);
        client.runtime().withState([&](lua_State* lua) {
            view.mRules.loadRules(lua, *view.mReplica);
            view.mPresentation = loadPresentation(lua, *view.mReplica);
        });
        view.resetMovement(actor);
        view.camera();
        auto meshes = local ? local->mLoadInteractionMesh
                            : EsmLoader::cacheInteractionMeshes([vfs = resources.getVFS()](const auto& shape) {
                                  return EsmLoader::loadInteractionMesh(shape, *vfs);
                              });
        view.mQueries = std::make_unique<Physics::Scene>(content.mGeometry, nullptr,
            std::vector<std::shared_ptr<const ESM::Pathgrid>>{}, std::move(meshes), view.mReplica->mDynamics);
        const auto interior = EsmLoader::describeInterior(content, *view.mReplica->mRecords);
        for (const auto& item : content.mPlacements)
        {
            auto& placed = view.mPlacements[item.mId];
            placed.mInitial = pose(item.mPosition);
            if (const auto open = content.mOpenDoors.find(item.mId); open != content.mOpenDoors.end())
                placed.mOpen = open->second;
        }
        for (const auto& light : interior.mLights)
            view.mPlacements.try_emplace(light.mId).first->second.mInitial = pose(light.mPosition);
        view.mScene = std::make_unique<MWRender::InteriorScene>(
            viewer, resources, content, interior, view.mPresentation.mNormalMapPattern);
        const auto policy = sessionRules(view.mReplica->mRecords)->mActorModels;
        if (!policy.empty())
            client.runtime().withState([&](lua_State* lua) {
                view.mActors
                    = std::make_unique<MWRender::InteriorActors>(lua, policy, resources, view.mScene->actorRoot());
            });
        view.syncPlacements();
    }

    SceneView::~SceneView() = default;

    void SceneView::beginGameplay(Client& client)
    {
        auto& view = *mImpl;
        view.mScene->attach();
        draw();
        client.ui().mMultiplayer = !view.mSession.isSinglePlayer();
        client.startWorldUi(view.mReplica, view.mSession.assignment()->mCharacter.toString(), {}, {});
        // Direct entry can bypass the transition out of a title input capture.
        const auto& environment = MWBase::Environment::get();
        if (!environment.getWindowManager()->isGuiMode())
            environment.getInputManager()->changeInputMode(false);
        Log(Debug::Verbose) << "Attached camera at " << view.mFeet.mX << ", " << view.mFeet.mY << ", "
                            << view.mFeet.mZ + view.mEyes << " yaw " << view.mInput.mYaw;
    }

    void SceneView::advance(Client& client, float dt, std::span<const int> presses, osg::Vec2f look)
    {
        auto& view = *mImpl;
        if (view.waiting() || view.arrived())
            return;
        auto& session = view.mSession;
        auto& state = view.mInput;
        state.mDeltaTime = dt;
        state.mSession = view.mId;
        state.mPrivate = session.isSinglePlayer();
        state.mCharacterReady = true;
        state.mCameraEnabled = state.mEnabled = !MWBase::Environment::get().getWindowManager()->isGuiMode();
        auto input = client.controls().sample(state, presses, client.ui().mWorldInput.get()).value_or(Movement{});
        if (const auto scripted = session.takeMovementRequest())
            view.mScripted = scripted;
        if (!state.mEnabled)
        {
            input = {};
            look = {};
            view.mScripted.reset();
        }
        else if (view.mScripted)
            input = *view.mScripted;
        if (!input.mHasFacing)
        {
            // Keep relative look within the same bounds as explicit movement requests.
            constexpr float pi = std::numbers::pi_v<float>;
            input.mYaw = std::remainder(state.mYaw + look.x(), 2 * pi);
            input.mPitch = std::clamp(state.mPitch + look.y(), -pi / 2, pi / 2);
        }
        view.mElapsed = dt;
        if (session.isSinglePlayer())
        {
            view.mScripted.reset();
            const auto pose = session.advanceLocal(dt, input);
            if (pose.mActor.mTravelSequence != view.mAccepted.mTravelSequence)
                return;
            view.mFeet = pose.mPosition;
            state.mYaw = pose.mActor.mYaw;
            state.mPitch = pose.mActor.mPitch;
            state.mGrounded = pose.mActor.mGrounded;
            state.mCurrentSpeed = pose.mSpeed;
        }
        else
        {
            view.mPrediction->advance(view.mRules, dt, input, [&](const Movement& sample) {
                view.mScripted.reset();
                return session.submitMovement(sample);
            });
            state.mYaw = input.mYaw;
            state.mPitch = input.mPitch;
        }
    }

    void SceneView::present(osgViewer::Viewer& viewer, Client& client)
    {
        if (mImpl->waiting())
            return;
        if (mImpl->arrived())
        {
            if (mImpl->mReplica->find(mImpl->mActor)->mState.mParent == mImpl->mCell)
                mImpl->resetMovement(mImpl->actor());
            else
            {
                // Prepare off-screen. Detach the old camera before attaching the destination.
                SceneView next(viewer, mImpl->mSession, client, mImpl->mId);
                mImpl = std::move(next.mImpl);
                mImpl->mScene->attach();
            }
        }
        draw();
    }

    void SceneView::draw()
    {
        auto& view = *mImpl;
        const auto& actor = view.actor();
        view.syncPlacements();
        if (view.mPrediction)
        {
            const auto& accepted = view.mSession.connectedClient().actors().at(view.mSession.assignment()->mActor);
            if (accepted != view.mAccepted)
            {
                view.mAccepted = accepted;
                const auto last = view.mPrediction->reconcile(view.mRules, accepted, actor.mPosition);
                if (last && last->mYaw == view.mInput.mYaw && last->mPitch == view.mInput.mPitch)
                    view.accept(actor);
            }
            const auto p = view.mPrediction->displayPosition();
            view.mFeet = { p.x(), p.y(), p.z() };
            view.mInput.mCurrentSpeed = view.mPrediction->speed();
            view.mInput.mGrounded = view.mPrediction->grounded();
        }
        view.mScene->drawCollision(*view.mQueries);
        view.camera();
        const auto& feet = view.mFeet;
        const osg::Vec3f eyes(feet.mX, feet.mY, feet.mZ + view.mEyes);
        const osg::Quat orientation
            = osg::Quat(-view.mPitch, osg::Vec3f(1, 0, 0)) * osg::Quat(-view.mYaw, osg::Vec3f(0, 0, 1));
        const auto forward = orientation * osg::Vec3f(0, 1, 0);
        const auto up = orientation * osg::Vec3f(0, 0, 1);
        const auto xyz = [](const osg::Vec3f& v) -> std::array<double, 3> { return { v.x(), v.y(), v.z() }; };
        view.mScene->setCamera({ xyz(eyes), xyz(forward), xyz(up) }, view.mPresentation.mProjection);
        MWBase::Environment::get().getSoundManager()->setListenerPosDir(eyes, forward, up, false);
    }

    std::optional<Physics::Hit> SceneView::cast(const Physics::Query& query) const
    {
        if (mImpl->waiting() || mImpl->arrived())
            return {};
        return mImpl->mQueries->cast(query);
    }
}
