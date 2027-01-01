#include "replicaworldview.hpp"
#include <components/luav2/replicacell.hpp>
#include "classes/services/cameraservice.hpp"
#include <components/misc/rotation.hpp>
#include <components/misc/vector.hpp>
#include <components/sceneutil/frameloop.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/inputmanager.hpp"
#include "../mwbase/soundmanager.hpp"
#include "../mwbase/windowmanager.hpp"
#include "../mwrender/replicaactorrenderer.hpp"
#include "../mwrender/interiorscene.hpp"
#include "../mwworld/ptr.hpp"
#include "client.hpp"
#include "presentation.hpp"

#include <components/debug/debuglog.hpp>
#include <components/esmloader/cellcollision.hpp>
#include <components/esmloader/interior.hpp>
#include <components/esmloader/worldcontent.hpp>
#include <components/luav2/recordcatalog.hpp>
#include <components/luav2/sessionrules.hpp>
#include <components/misc/convert.hpp>
#include <components/network/movementtick.hpp>
#include <components/network/prediction.hpp>
#include <components/network/session.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/vfs/manager.hpp>
#include <components/vfs/recursivedirectoryiterator.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace LuaV2
{
    namespace
    {
        Physics::Transform pose(const ESM::Position& position)
        {
            const auto rotation = Misc::Convert::makeRotation(position);
            return { { position.pos[0], position.pos[1], position.pos[2] },
                { static_cast<float>(rotation.x()), static_cast<float>(rotation.y()), static_cast<float>(rotation.z()),
                    static_cast<float>(rotation.w()) } };
        }

        struct Emitter
        {
            std::uint32_t mId;
            Misc::Vec3f mPosition;
            VFS::Path::Normalized mFile;
            float mGain, mNear, mFar;
            bool mSpatial, mDry;
            std::shared_ptr<Misc::Vec3f> mActive;
        };

        struct Placement
        {
            EsmLoader::PlacementSequences mSequences;
            std::string mModel;
            float mScale = 1;
            Physics::Transform mInitial;
            std::optional<Physics::Transform> mOpen;
            std::optional<Physics::KinematicMotion> mMotion;
            double mElapsed = 0;
            bool mEnabled = true;
            bool mLooseItem = false;
            float mProgress = 0;
            std::optional<std::uint32_t> mRevision;
            std::vector<Physics::RigidState> mPrevious;
            float mBlend = 1;
        };
    }

    struct ReplicaWorldView::Impl
    {
        Network::Session& mSession;
        unsigned mId;
        std::shared_ptr<World> mReplica;
        std::string mActor;
        std::string mCell;
        MovementService mRules;
        std::unique_ptr<Physics::Scene> mQueries;
        std::unique_ptr<MWRender::InteriorScene> mScene;
        std::vector<Emitter> mEmitters;
        std::map<std::uint32_t, Placement> mPlacements;
        Presentation mPresentation;
        Runtime& mRuntime;
        ControlState mInput;
        Movement mMovement;
        float mDistance = 0;
        float mRadius = 0;
        Point mFeet;
        float mVerticalVelocity = 0;
        glm::dvec3 mOrbitOffset{ 0.0 };
        float mEyes = 0;
        float mYaw = 0;
        float mPitch = 0;
        float mElapsed = 0;
        float mPausedElapsed = 0;
        std::string mFocus;
        float mFocusElapsed = 0;
        Misc::Vec3f mStartEye;
        float mStartYaw = 0;
        float mStartPitch = 0;
        std::optional<Network::Prediction> mPrediction;
        Network::ActorState mAccepted{};
        std::optional<Movement> mScripted;

        void resize(const SceneUtil::FrameLoop& viewer)
        {
            mPresentation.mProjection.mWidth = viewer.width();
            mPresentation.mProjection.mHeight = viewer.height();
        }

        void camera()
        {
            using namespace LuaUtil::Binding;
            mRuntime.withState([&](lua_State* lua) {
                StackGuard guard(lua);
                mPresentation.mCamera.push(lua);
                lua_pushnumber(lua, mInput.mYaw);
                lua_pushnumber(lua, mInput.mPitch);
                if (const auto* preview = CameraService::preview(lua))
                    lua_pushnumber(lua, preview->mYaw);
                else
                    lua_pushnil(lua);
                lua_pushboolean(lua, mInput.mThirdPerson);
                call(lua, 4, 5);
                mEyes = static_cast<float>(checkNumber(lua, -5));
                mYaw = static_cast<float>(checkNumber(lua, -4));
                mPitch = static_cast<float>(checkNumber(lua, -3));
                mDistance = lua_isnil(lua, -2) ? 0.f : static_cast<float>(checkNumber(lua, -2));
                mRadius = lua_isnil(lua, -1) ? 0.f : static_cast<float>(checkNumber(lua, -1));
                if (!(mDistance >= 0 && mDistance <= 10000 && mRadius >= 0 && mRadius <= 256))
                    throw std::invalid_argument("Invalid camera boom");
                if (!(mEyes > 0 && mEyes <= mReplica->mCharacterSettings.mHeight) || !std::isfinite(mYaw)
                    || !std::isfinite(mPitch))
                    throw std::invalid_argument("Invalid camera pose");

                mOrbitOffset = glm::dvec3(0.0);
                if (const auto* preview = CameraService::preview(lua); preview && preview->mOrbit != 0)
                {
                    // Keep the preview pivot fixed in world space as the camera circles it.
                    const auto displacement = [&](double yaw) {
                        return glm::dvec3(preview->mRight * std::cos(yaw) + preview->mForward * std::sin(yaw),
                            preview->mForward * std::cos(yaw) - preview->mRight * std::sin(yaw), 0.0);
                    };
                    const auto pivot = displacement(mYaw);
                    mYaw += static_cast<float>(preview->mOrbit);
                    mOrbitOffset = pivot - displacement(mYaw);
                }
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
            mVerticalVelocity = state.mInertia.mZ;
        }

        void loadEmitters(const EsmLoader::CellContent& content, const VFS::Manager& vfs)
        {
            const auto& records = *mReplica->mRecords;
            for (const auto& source : content.mScenery)
            {
                const auto* def = records.find(source.mBase.getRefIdString());
                if (!def)
                    continue;
                if (const auto it = def->mFields.find("SoundId"); it != def->mFields.end())
                    def = records.find(std::get<std::string>(it->second));
                if (!def || !def->mFields.contains("Loop") || !std::get<bool>(def->mFields.at("Loop")))
                    continue;
                const auto& fields = def->mFields;
                const auto& file = std::get<std::string>(fields.at("File"));
                if (file.empty())
                    continue;
                VFS::Path::Normalized path("sound");
                path /= std::string_view(file);
                if (path.value().ends_with('/'))
                {
                    // A directory represents a pool of variants. Keep the choice stable across cell reloads.
                    std::vector<VFS::Path::Normalized> variants;
                    for (const auto& entry : vfs.getRecursiveDirectoryIterator(VFS::Path::NormalizedView(path)))
                    {
                        const auto ext = entry.extension().value();
                        if (ext == "wav" || ext == "mp3" || ext == "ogg")
                            variants.push_back(entry);
                    }
                    if (!variants.empty())
                        path = variants[source.mId % variants.size()];
                }
                else if (!vfs.exists(path))
                {
                    for (const auto* ext : { ".ogg", ".mp3", ".wav" })
                    {
                        auto candidate = std::string(path.value());
                        const auto dot = candidate.rfind('.');
                        if (dot != std::string::npos)
                            candidate.resize(dot);
                        VFS::Path::Normalized alternate(candidate + ext);
                        if (vfs.exists(alternate))
                        {
                            path = alternate;
                            break;
                        }
                    }
                }
                const auto number
                    = [&](const char* key) { return static_cast<float>(std::get<double>(fields.at(key))); };
                mEmitters.push_back({ source.mId, source.mPosition.asVec3(), std::move(path), number("Volume"),
                    number("MinDistance"), number("MaxDistance"), std::get<bool>(fields.at("Spatial")),
                    std::get<bool>(fields.at("IgnoreEnvironment")), {} });
            }
        }

        void syncEmitters()
        {
            for (auto& source : mEmitters)
            {
                const auto object = mReplica->find(std::to_string(source.mId));
                if (mReplica->mSuppressedPlacements.contains(source.mId)
                    || (object
                        && (object->mState.mParent != mCell
                            || (object->mState.mAttributes.contains("Disabled")
                                && object->mState.mAttributes.at("Disabled") == Value(true)))))
                {
                    source.mActive.reset();
                    continue;
                }
                if (object)
                {
                    const auto& p = object->mState.mPosition;
                    source.mPosition = Misc::Vec3f(p.mX, p.mY, p.mZ);
                }
                if (source.mActive)
                {
                    *source.mActive = source.mPosition;
                    continue;
                }
                source.mActive = std::make_shared<Misc::Vec3f>(source.mPosition);
                const bool started = MWBase::Environment::get().getSoundManager()->playSceneLoop(source.mFile,
                    source.mActive, source.mGain, source.mNear, source.mFar, source.mSpatial, source.mDry);
                Log(Debug::Verbose) << "Scene loop " << source.mId << " " << source.mFile.value()
                                    << " started=" << started;
            }
        }

        void syncPlacements(MWRender::ReplicaActorRenderer* actors, float focusBlend = 0)
        {
            syncEmitters();
            const auto dt = std::exchange(mElapsed, 0.f);
            if (actors)
                mRuntime.withState([&](lua_State* lua) {
                    const auto eye = glm::dvec3(mFeet.mX, mFeet.mY, mFeet.mZ + mEyes) + mOrbitOffset;
                    const auto camera
                        = glm::rotate(glm::translate(glm::dmat4(1.), eye), -double(mYaw), glm::dvec3(0, 0, 1));
                    const LuaV2::ReplicaCell cells[]{ { *mReplica, mCell } };
                    actors->update(lua, *mReplica, cells, mActor, dt, 1. / Network::replicationHz,
                        glm::rotate(camera, -double(mPitch), glm::dvec3(1, 0, 0)),
                        { mFeet.mX, mFeet.mY, mFeet.mZ }, mYaw, mMovement, mDistance > 0,
                        mInput.mGrounded, mVerticalVelocity, mFocus, std::exchange(mPausedElapsed, 0.f), focusBlend);
                });
            for (auto& [id, entry] : mPlacements)
            {
                const auto object = mReplica->find(std::to_string(id));
                const auto* state = object ? &object->mState : nullptr;
                bool enabled = (!entry.mLooseItem || state) && !mReplica->mSuppressedPlacements.contains(id);
                if (state)
                {
                    const auto disabled = state->mAttributes.find("Disabled");
                    enabled = enabled && state->mParent == mCell
                        && (disabled == state->mAttributes.end() || disabled->second != Value(true));
                }
                float progress = 0;
                const bool tracked = mQueries->hasTrack(id);
                const EsmLoader::PlacementSequence* clip = nullptr;
                if (state && !entry.mSequences.empty())
                {
                    const auto attr = state->mAttributes.find("AnimationSequence");
                    if (attr != state->mAttributes.end())
                        if (const auto* name = std::get_if<std::string>(&attr->second))
                            if (const auto it = entry.mSequences.find(*name); it != entry.mSequences.end())
                                clip = &it->second;
                }
                if ((entry.mOpen || tracked || clip) && state)
                {
                    if (entry.mMotion != state->mMotion)
                    {
                        entry.mMotion = state->mMotion;
                        entry.mElapsed = 0;
                    }
                    else if (entry.mMotion && !entry.mMotion->mPaused)
                        entry.mElapsed += dt;
                    progress = entry.mMotion ? entry.mMotion->sample(entry.mElapsed) : (clip || state->mOpen ? 1.f : 0.f);
                }
                const auto revision = state ? std::optional(state->mRevision) : std::nullopt;
                if (tracked && state && !state->mRigidBodies.empty() && mQueries->releaseParts(id, state->mRigidBodies))
                {
                    entry.mRevision.reset();
                    if (actors)
                        actors->updateEffect(id, {}, {}, glm::dmat4(1.), 0);
                }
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
                if (actors && !entry.mSequences.empty())
                {
                    const auto& [x, y, z] = transform.mPosition;
                    const auto& q = transform.mRotation;
                    const auto matrix = glm::translate(glm::dmat4(1.), glm::dvec3(x, y, z))
                        * glm::mat4_cast(glm::dquat(q[3], q[0], q[1], q[2]));
                    const bool playing = enabled && clip && progress < 1;
                    actors->updateEffect(id, entry.mModel,
                        playing ? std::string_view(std::get<std::string>(state->mAttributes.at("AnimationSequence")))
                                : std::string_view{},
                        glm::scale(matrix, glm::dvec3(entry.mScale)), playing ? progress * clip->mSeconds : 0.f);
                }
                if (tracked)
                    mScene->updateParts(id, mQueries->setProgress(id, progress, !clip && state && !state->mOpen,
                        clip && clip->mTrack ? &clip->mTrack : nullptr));
                else
                {
                    mQueries->setTransform(id, transform);
                    if (clip && clip->mTrack)
                        mScene->updateParts(id, clip->mTrack(progress));
                }
            }
        }
    };

    ReplicaWorldView::ReplicaWorldView(SceneUtil::FrameLoop& viewer, Network::Session& session, Client& client, unsigned id)
    {
        mImpl = loadInterior(viewer, session, client, id);
        mImpl->syncPlacements(mActors.get());
    }

    std::unique_ptr<ReplicaWorldView::Impl> ReplicaWorldView::loadInterior(
        SceneUtil::FrameLoop& viewer, Network::Session& session, Client& client, unsigned id)
    {
        auto next = std::make_unique<Impl>(session, id, client.runtime());
        auto& view = *next;
        const auto& actor = view.actor();
        view.mCell = actor.mParent;
        const auto cell = view.mReplica->find(view.mCell);
        if (!cell || cell->mState.mKind != Kind::Cell || cell->mState.mName.empty())
            throw std::runtime_error("Missing assigned scene");
        auto& resources = *MWBase::Environment::get().getResourceSystem();
        const auto& name = cell->mState.mName;
        const auto& local = session.localContent();
        std::optional<EsmLoader::CellContent> loaded;
        std::vector<LuaV2::ObjectState> remoteObjects;
        if (!local || local->mCellName != name)
        {
            if (local)
                loaded = local->readCell(name);
            else
            {
                auto remote = EsmLoader::loadWorldContent(session.content(), name);
                remoteObjects = std::move(remote.mInventory.mPlaced);
                loaded = std::move(remote);
            }
            EsmLoader::loadCollision(*loaded, *resources.getVFS());
        }
        const EsmLoader::CellContent& content = loaded ? *loaded : static_cast<const EsmLoader::CellContent&>(*local);
        client.runtime().withState([&](lua_State* lua) {
            using namespace LuaUtil::Binding;
            lua_newtable(lua);
            for (const auto& item : content.mPlacements)
            {
                const auto id = item.mId;
                const auto mechanism = content.mMechanisms.find(id);
                const auto clips = content.mSequences.find(id);
                if (mechanism == content.mMechanisms.end() && clips == content.mSequences.end())
                    continue;
                lua_newtable(lua);
                const auto publish = [&](const auto& keys, const auto& sequence) {
                    lua_newtable(lua);
                    int index = 0;
                    for (const auto& [time, text] : keys)
                    {
                        lua_newtable(lua);
                        lua_pushnumber(lua, time);
                        lua_setfield(lua, -2, "Time");
                        pushString(lua, text);
                        lua_setfield(lua, -2, "Text");
                        lua_setreadonly(lua, -1, true);
                        lua_rawseti(lua, -2, ++index);
                    }
                    lua_setreadonly(lua, -1, true);
                    lua_setfield(lua, -2, sequence.c_str());
                };
                if (mechanism != content.mMechanisms.end())
                {
                    const auto& rule = mechanism->second;
                    publish(rule.mEvents, rule.mSequence);
                    publish(rule.mReverseEvents, rule.mReverseSequence);
                }
                if (clips != content.mSequences.end())
                    for (const auto& [name, clip] : clips->second)
                        publish(clip.mEvents, name);
                lua_setfield(lua, -2, std::to_string(id).c_str());
            }
            lua_rawsetfield(lua, LUA_REGISTRYINDEX, "Numidium.Animation.Sequences");
            view.mRules.loadRules(lua, *view.mReplica);
            CameraService::clearPreview(lua);
            view.mPresentation = loadPresentation(lua, view.mReplica->mRecords);
        });
        view.resetMovement(actor);
        const auto initial = actor.mAttributes.find("InitialThirdPerson");
        view.mInput.mThirdPerson = initial != actor.mAttributes.end() && initial->second == Value(true);
        view.camera();
        auto meshes = local ? local->mLoadInteractionMesh
                            : EsmLoader::cacheInteractionMeshes([vfs = resources.getVFS()](const auto& shape) {
                                  return EsmLoader::loadInteractionMesh(shape, *vfs);
                              });
        view.mQueries = std::make_unique<Physics::Scene>(content.mGeometry, nullptr,
            std::vector<std::shared_ptr<const Navigation::PathNetwork>>{}, std::move(meshes), view.mReplica->mDynamics);
        const auto interior = EsmLoader::describeInterior(content, *view.mReplica->mRecords);
        auto& projection = view.mPresentation.mProjection;
        if (interior.mFogClipDistance > projection.mNear)
            projection.mFar = std::min(projection.mFar, interior.mFogClipDistance);
        for (const auto& item : content.mPlacements)
        {
            auto& placed = view.mPlacements[item.mId];
            placed.mInitial = pose(item.mPosition);
            if (const auto it = content.mSequences.find(item.mId); it != content.mSequences.end())
            {
                placed.mSequences = it->second;
                placed.mModel = item.mModel.value();
                placed.mScale = item.mScale;
            }
            if (const auto open = content.mOpenDoors.find(item.mId); open != content.mOpenDoors.end())
                placed.mOpen = open->second;
        }
        // A looted placement may be absent from this peer's snapshot, including on late join.
        const auto& objects = !local ? remoteObjects : loaded ? content.mObjects : local->mInventory.mPlaced;
        for (const auto& object : objects)
            if (object.mStack)
                if (const auto it = view.mPlacements.find(object.mNetworkId); it != view.mPlacements.end())
                    it->second.mLooseItem = true;
        for (const auto& light : interior.mLights)
            view.mPlacements.try_emplace(light.mId).first->second.mInitial = pose(light.mPosition);
        view.loadEmitters(content, *resources.getVFS());
        view.resize(viewer);
        auto* presenter = dynamic_cast<MWRender::WorldPresenter*>(viewer.presenter());
        if (!presenter)
            throw std::runtime_error("No world presenter available");
        view.mScene = std::make_unique<MWRender::InteriorScene>(
            *presenter, resources, content, interior, view.mPresentation.mNormalMapPattern);
        const auto& policy = sessionRules(view.mReplica->mRecords)->mActorModels;
        if (!mActors && !policy.empty())
            client.runtime().withState([&](lua_State* lua) {
                mActors = std::make_unique<MWRender::ReplicaActorRenderer>(lua, policy, resources);
            });
        if (mActors)
        {
            mActors->clearEffects();
            view.mScene->setActors(mActors->source());
        }
        return next;
    }

    ReplicaWorldView::~ReplicaWorldView() = default;

    void ReplicaWorldView::beginGameplay(Client& client)
    {
        auto& view = *mImpl;
        view.mScene->attach();
        client.ui().mMultiplayer = !view.mSession.isSinglePlayer();
        client.startWorldUi(view.mReplica, view.mSession.assignment()->mCharacter.toString(), {}, {});
        draw(client);
        // Direct entry can bypass the transition out of a title input capture.
        const auto& environment = MWBase::Environment::get();
        if (!environment.getWindowManager()->isGuiMode())
            environment.getInputManager()->changeInputMode(false);
        Log(Debug::Verbose) << "Attached camera at " << view.mFeet.mX << ", " << view.mFeet.mY << ", "
                            << view.mFeet.mZ + view.mEyes << " yaw " << view.mInput.mYaw;
    }

    void ReplicaWorldView::advancePaused(float dt)
    {
        mImpl->mPausedElapsed = dt;
    }

    void ReplicaWorldView::advance(Client& client, float dt, std::span<const int> presses, Misc::Vec2f look)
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
        const auto& flags = view.actor().mAttributes;
        const auto disabled = [&](std::string_view key) {
            const auto it = flags.find(key);
            return it != flags.end() && it->second == Value(true);
        };
        const bool gameplay = !MWBase::Environment::get().getWindowManager()->isGuiMode();
        state.mEnabled = gameplay && !disabled("PlayerControlsDisabled");
        state.mCameraEnabled = gameplay && !disabled("PlayerLookingDisabled");
        state.mStance = view.mMovement.mStance == Stance::Weapon ? "Weapon"
            : view.mMovement.mStance == Stance::Spell ? "Spell" : "Nothing";
        state.mInStance = view.mMovement.mStance != Stance::Relaxed;
        auto input = client.controls().sample(state, presses, client.ui().mWorldInput.get()).value_or(Movement{});
        if (const auto& actions = client.controls().actions())
        {
            input.mStance = actions->mStance.empty() ? view.mMovement.mStance
                : actions->mStance == "Weapon" ? Stance::Weapon
                : actions->mStance == "Spell" ? Stance::Spell : Stance::Relaxed;
            input.mBlocking = actions->mBlocking;
        }
        if (const auto scripted = session.takeMovementRequest())
            view.mScripted = scripted;
        if (!state.mEnabled)
        {
            input = {};
            view.mScripted.reset();
        }
        else if (view.mScripted)
            input = *view.mScripted;
        if (!state.mCameraEnabled)
        {
            input.mYaw = state.mYaw;
            input.mPitch = state.mPitch;
            input.mHasFacing = true;
        }
        else if (!input.mHasFacing)
        {
            // Keep relative look within the same bounds as explicit movement requests.
            constexpr float pi = std::numbers::pi_v<float>;
            input.mYaw = std::remainder(state.mYaw + look.x(), 2 * pi);
            input.mPitch = std::clamp(state.mPitch + look.y(), -pi / 2, pi / 2);
        }
        if (!state.mEnabled)
        {
            input.mThirdPerson = state.mThirdPerson;
            input.mStance = view.mMovement.mStance;
        }
        state.mThirdPerson = input.mThirdPerson;
        view.mMovement = input;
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
            view.mVerticalVelocity = pose.mActor.mInertia.mZ;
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

    void ReplicaWorldView::present(SceneUtil::FrameLoop& viewer, Client& client)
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
                mImpl = loadInterior(viewer, mImpl->mSession, client, mImpl->mId);
                mImpl->mScene->attach();
            }
        }
        mImpl->resize(viewer);
        draw(client);
    }

    void ReplicaWorldView::draw(Client& client)
    {
        auto& view = *mImpl;
        const auto& actor = view.actor();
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
            view.mVerticalVelocity = view.mPrediction->verticalVelocity();
        }
        view.camera();
        const auto& focus = client.camera().focus();
        const auto previous = std::move(view.mFocus);
        view.mFocus.clear();
        if (focus && focus->mActor != view.mActor)
        {
            const auto target = view.mReplica->find(focus->mActor);
            if (target && target->mState.mParent == view.mCell && view.mReplica->actors().contains(focus->mActor))
                view.mFocus = focus->mActor;
        }
        const bool starting = previous != view.mFocus;
        if (starting)
            view.mFocusElapsed = 0;
        float blend = 0;
        if (focus && !view.mFocus.empty())
        {
            view.mFocusElapsed += view.mElapsed + view.mPausedElapsed;
            const float t = focus->mDuration > 0 ? std::min(1.f, view.mFocusElapsed / focus->mDuration) : 1.f;
            blend = t * t * (3.f - 2.f * t);
        }
        view.syncPlacements(mActors.get(), blend);
        view.mScene->drawCollision(*view.mQueries);
        const auto& feet = view.mFeet;
        const auto offset = glm::vec3(view.mOrbitOffset);
        Misc::Vec3f eyes(feet.mX + offset.x, feet.mY + offset.y, feet.mZ + view.mEyes + offset.z);
        const auto orientation = [&] {
            return Misc::Rotation(-view.mPitch, Misc::Vec3f(1, 0, 0)) * Misc::Rotation(-view.mYaw, Misc::Vec3f(0, 0, 1));
        };
        if (view.mDistance > 0)
        {
            const auto forward = orientation() * Misc::Vec3f(0, 1, 0);
            const auto end = eyes - forward * view.mDistance;
            const auto hit = view.mQueries->cast({ { eyes.x(), eyes.y(), eyes.z() }, { end.x(), end.y(), end.z() },
                view.mRadius, 2 * view.mRadius });
            eyes -= forward * (view.mDistance * (hit ? hit->mFraction : 1.f));
        }
        auto projection = view.mPresentation.mProjection;
        glm::dvec3 position;
        if (focus && !view.mFocus.empty() && mActors && mActors->getPosition(view.mFocus, position))
        {
            // Start at the collision-adjusted player view. Track the displayed actor pose, not network samples.
            if (starting)
            {
                view.mStartEye = eyes;
                view.mStartYaw = view.mYaw;
                view.mStartPitch = view.mPitch;
            }
            constexpr double pi = std::numbers::pi;
            const double heading = std::atan2(feet.mX - position.x, feet.mY - position.y);
            const auto targetEye = position + glm::dvec3(focus->mDistance * std::sin(heading),
                focus->mDistance * std::cos(heading), focus->mHeight);
            const Misc::Vec3f end(static_cast<float>(targetEye.x), static_cast<float>(targetEye.y),
                static_cast<float>(targetEye.z));
            eyes = view.mStartEye + (end - view.mStartEye) * blend;
            view.mYaw = view.mStartYaw + blend * static_cast<float>(std::remainder(heading + pi - view.mStartYaw, 2 * pi));
            view.mPitch = view.mStartPitch * (1.f - blend);
            if (focus->mVerticalFov)
                projection.mVerticalFovDegrees = std::lerp(projection.mVerticalFovDegrees, *focus->mVerticalFov, blend);
        }
        else
            view.mFocus.clear();
        const auto rotation = orientation();
        const auto forward = rotation * Misc::Vec3f(0, 1, 0);
        const auto up = rotation * Misc::Vec3f(0, 0, 1);
        const auto xyz = [](const Misc::Vec3f& v) -> std::array<double, 3> { return { v.x(), v.y(), v.z() }; };
        view.mScene->setCamera({ xyz(eyes), xyz(forward), xyz(up) }, projection);
        client.camera().setSceneYaw(view.mYaw);
        MWBase::Environment::get().getSoundManager()->setListenerPosDir(eyes, forward, up, false);
    }

    std::optional<ClientHit> ReplicaWorldView::castReplica(
        const Physics::Query& query, bool ignoreActors, const ObjectFilter& filter) const
    {
        if (mImpl->waiting() || mImpl->arrived())
            return {};

        const Physics::BodyFilter accepts = [&](std::uint32_t id) {
            return (!query.mFilter || (*query.mFilter)(id)) && (!filter || filter(std::to_string(id)));
        };
        auto filtered = query;
        filtered.mFilter = &accepts;
        auto hit = mImpl->mQueries->cast(filtered);
        std::string id = hit && hit->mBodyId ? std::to_string(*hit->mBodyId) : std::string{};

        // Actors use replicated movement bounds, separate from the cell's rigid bodies.
        // Test the displayed pose against the nearest surface so scenery still occludes actors.
        if (!ignoreActors)
        {
            for (const auto& [key, actor] : mImpl->mReplica->actors())
            {
                const auto& state = actor->mState;
                if (key == mImpl->mActor || state.mParent != mImpl->mCell || !isSolidActor(state)
                    || (filter && !filter(key)))
                    continue;
                auto feet = state.mPosition;
                glm::dvec3 position;
                if (mActors && mActors->getPosition(key, position))
                    feet = { float(position.x), float(position.y), float(position.z) };
                const auto candidate = Physics::castActor(query, { feet, state.mBounds });
                if (candidate && (!hit || candidate->mFraction < hit->mFraction))
                {
                    hit = candidate;
                    id = key;
                }
            }
        }
        if (!hit)
            return {};
        return ClientHit{ *hit, std::move(id) };
    }

    std::optional<Physics::Hit> ReplicaWorldView::cast(const Physics::Query& query) const
    {
        if (mImpl->waiting() || mImpl->arrived())
            return {};
        return mImpl->mQueries->cast(query);
    }
}
