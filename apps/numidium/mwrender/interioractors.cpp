#include "interioractors.hpp"

#include <components/debug/debuglog.hpp>
#include <components/lua/binding.hpp>
#include <components/luav2/world.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/misc/strings/lower.hpp>
#include <components/nif/node.hpp>
#include <components/nifosg/controller.hpp>
#include <components/resource/imagemanager.hpp>
#include <components/resource/niffilemanager.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/resource/scenemanager.hpp>
#include <components/sceneutil/lightmanager.hpp>
#include <components/sceneutil/skeleton.hpp>

#include <osg/MatrixTransform>
#include <osg/PositionAttitudeTransform>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>

namespace MWRender
{
    namespace
    {
        using namespace LuaUtil::Binding;
        using Path = VFS::Path::Normalized;
        using Bones = std::map<std::string, osg::MatrixTransform*>;
        struct Outfit
        {
            std::vector<Path> mBody;
            std::vector<Path> mHead;
        };

        Path asset(std::string_view path)
        {
            return Misc::ResourceHelpers::correctMeshPath(Path(path));
        }

        std::string field(lua_State* lua, const char* key)
        {
            lua_rawgetfield(lua, -1, key);
            const std::string value(checkString(lua, -1));
            lua_pop(lua, 1);
            return value;
        }

        std::vector<Path> parts(lua_State* lua, const char* name)
        {
            std::vector<Path> result;
            lua_rawgetfield(lua, -1, name);
            const int count = lua_objlen(lua, -1);
            for (int i = 1; i <= count; ++i)
            {
                lua_rawgeti(lua, -1, i);
                result.push_back(asset(checkString(lua, -1)));
                lua_pop(lua, 1);
            }
            lua_pop(lua, 1);
            return result;
        }

        // A standalone skeleton has no drawables. Build its transform hierarchy
        // before attaching skins so empty bones survive scene graph optimization.
        void appendBones(
            const Nif::NiNode& node, osg::Group& parent, Bones& bones, std::set<const Nif::NiNode*>& visited)
        {
            if (!visited.insert(&node).second)
                return;
            osg::ref_ptr<osg::MatrixTransform> transform = new osg::MatrixTransform(node.mTransform.toMatrix());
            transform->setDataVariance(osg::Object::DYNAMIC);
            transform->setName(node.mName);
            parent.addChild(transform);
            bones.emplace(Misc::StringUtils::lowerCase(node.mName), transform.get());
            for (const auto& child : node.mChildren)
                if (!child.empty())
                    if (const auto* bone = dynamic_cast<const Nif::NiNode*>(child.getPtr()))
                        appendBones(*bone, *transform, bones, visited);
        }

        // Evaluate the four active control points of a clamped cubic KF track.
        template <std::size_t N>
        bool sampleSpline(const Nif::NiBSplineCompTransformInterpolator& spline, float time, uint32_t handle,
            float offset, float range, std::array<float, N>& result)
        {
            if (spline.mBasisData.empty() || spline.mSplineData.empty() || !(spline.mStopTime > spline.mStartTime))
                return false;
            const auto count = spline.mBasisData->mNumControlPoints;
            const auto& data = spline.mSplineData->mCompactControlPoints;
            if (count < 4 || handle >= data.size() || count > (data.size() - handle) / N)
                return false;
            const float end = static_cast<float>(count - 3);
            const float t
                = std::clamp((time - spline.mStartTime) / (spline.mStopTime - spline.mStartTime), 0.f, 1.f) * end;
            if (!std::isfinite(t))
                return false;
            const auto base = std::min(static_cast<unsigned>(t), count - 4);
            std::array<std::array<float, N>, 4> p;
            for (unsigned j = 0; j < 4; ++j)
                for (size_t k = 0; k < N; ++k)
                    p[j][k] = offset + range * (data[handle + (base + j) * N + k] / 32767.f);
            for (unsigned r = 1; r <= 3; ++r)
                for (unsigned j = 3; j >= r; --j)
                {
                    const float lo = std::max(0.f, static_cast<float>(base + j) - 3.f);
                    const float hi = std::min(end, static_cast<float>(base + j + 1 - r));
                    for (size_t k = 0; k < N; ++k)
                        p[j][k] = std::lerp(p[j - 1][k], p[j][k], (t - lo) / (hi - lo));
                }
            result = p[3];
            return true;
        }

        struct Channel
        {
            Nif::NiQuatTransform mBase;
            const Nif::NiBSplineCompTransformInterpolator* mSpline = nullptr;
            osg::ref_ptr<NifOsg::KeyframeController> mKeys;
        };

        struct Clip
        {
            float mStart = 0;
            float mDuration = 1;
            std::map<std::string, Channel> mTracks;

            Nif::NIFFilePtr mFile;

            void load(Nif::NIFFilePtr file)
            {
                mFile = std::move(file);
                for (const auto& record : mFile->mRecords)
                {
                    const auto* sequence = dynamic_cast<const Nif::NiControllerSequence*>(record.get());
                    if (!sequence || !(sequence->mStopTime > sequence->mStartTime))
                        continue;
                    mStart = sequence->mStartTime;
                    mDuration = sequence->mStopTime - mStart;
                    for (const auto& block : sequence->mControlledBlocks)
                    {
                        if (block.mInterpolator.empty())
                            continue;
                        const auto* channel
                            = dynamic_cast<const Nif::NiTransformInterpolator*>(block.mInterpolator.getPtr());
                        const auto* spline = dynamic_cast<const Nif::NiBSplineCompTransformInterpolator*>(
                            block.mInterpolator.getPtr());
                        if (!channel && !spline)
                            continue;
                        auto name = block.mNodeName;
                        if (!block.mStringPalette.empty())
                        {
                            const auto& palette = block.mStringPalette->mPalette;
                            const auto offset = block.mNodeNameOffset;
                            if (offset >= palette.size())
                                continue;
                            name = palette.substr(offset, palette.find('\0', offset) - offset);
                        }
                        auto& track = mTracks[Misc::StringUtils::lowerCase(name)];
                        if (spline)
                        {
                            track.mBase = spline->mValue;
                            track.mSpline = spline;
                            continue;
                        }
                        track.mBase = channel->mDefaultValue;
                        if (!channel->mData.empty())
                            track.mKeys = new NifOsg::KeyframeController(*channel->mData.getPtr());
                    }
                    break;
                }
            }

            void apply(const Bones& bones, float time) const
            {
                const float sample = mStart + std::fmod(time, mDuration);
                for (const auto& [name, channel] : mTracks)
                {
                    const auto bone = bones.find(name);
                    if (bone == bones.end())
                        continue;
                    auto transform = channel.mBase;
                    if (const auto* spline = channel.mSpline)
                    {
                        std::array<float, 3> pos;
                        std::array<float, 4> q;
                        if (sampleSpline(*spline, sample, spline->mTranslationHandle, spline->mTranslationOffset,
                                spline->mTranslationHalfRange, pos))
                            transform.mTranslation.set(pos[0], pos[1], pos[2]);
                        if (sampleSpline(*spline, sample, spline->mRotationHandle, spline->mRotationOffset,
                                spline->mRotationHalfRange, q))
                        {
                            osg::Quat rotation(q[1], q[2], q[3], q[0]);
                            if (rotation.length2() > 0)
                                transform.mRotation = rotation / rotation.length();
                        }
                    }
                    else if (channel.mKeys)
                    {
                        const auto keys = channel.mKeys->sample(sample);
                        if (keys.mRotation)
                            transform.mRotation = *keys.mRotation;
                        if (keys.mTranslation)
                            transform.mTranslation = *keys.mTranslation;
                    }
                    // Missing KF components use a negative float sentinel. Retain the bind component.
                    auto matrix = bone->second->getMatrix();
                    if (std::abs(transform.mRotation.length2() - 1) < 0.01)
                        matrix.setRotate(transform.mRotation);
                    if (transform.mTranslation.length2() < 1e8f)
                        matrix.setTrans(transform.mTranslation);
                    bone->second->setMatrix(matrix);
                }
            }
        };

        struct Actor
        {
            osg::ref_ptr<osg::PositionAttitudeTransform> mRoot = new osg::PositionAttitudeTransform;
            Bones mBones;
            float mTime = 0;
            float mWalking = 0;
        };
    }

    struct InteriorActors::Impl
    {
        Resource::ResourceSystem& mResources;
        osg::Group& mParent;
        Path mSkeleton;
        std::string mHead;
        Clip mIdle;
        Clip mWalk;
        std::map<std::string, Outfit> mOutfits;
        std::map<std::string, Actor> mActors;

        Impl(Resource::ResourceSystem& resources, osg::Group& parent)
            : mResources(resources)
            , mParent(parent)
        {
        }

        void create(Actor& actor, const Outfit& outfit)
        {
            auto* models = mResources.getSceneManager();
            auto skeleton = mResources.getNifFileManager()->get(mSkeleton);
            osg::ref_ptr<SceneUtil::Skeleton> rig = new SceneUtil::Skeleton;
            std::set<const Nif::NiNode*> visited;
            for (const auto* root : skeleton->mRoots)
                if (const auto* bone = dynamic_cast<const Nif::NiNode*>(root))
                    appendBones(*bone, *rig, actor.mBones, visited);
            rig->setActive(SceneUtil::Skeleton::Active);
            // Keep the material hierarchy of each skin, but remove its private
            // skeleton wrapper so geometry binds to the animated bones above.
            const auto attach = [&](const Path& path, osg::Group* parent) {
                const auto part = models->getInstance(path);
                if (auto* skin = dynamic_cast<SceneUtil::Skeleton*>(part.get()))
                    rig->addChild(new osg::Group(*skin));
                else
                    parent->addChild(part);
            };
            for (const auto& path : outfit.mBody)
                attach(path, rig);
            if (const auto head = actor.mBones.find(mHead); head != actor.mBones.end() && !outfit.mHead.empty())
            {
                // Rigid accessories use the face mesh's local axes. Reuse the
                // first skin's inverse bind so they follow its main bone.
                osg::ref_ptr<osg::MatrixTransform> socket = new osg::MatrixTransform;
                const auto face = mResources.getNifFileManager()->get(outfit.mHead.front());
                for (const auto& record : face->mRecords)
                {
                    const auto* skin = dynamic_cast<const Nif::NiSkinInstance*>(record.get());
                    if (!skin || skin->mData.empty())
                        continue;
                    for (size_t i = 0; i < skin->mBones.size() && i < skin->mData->mBones.size(); ++i)
                        if (!skin->mBones[i].empty() && Misc::StringUtils::lowerCase(skin->mBones[i]->mName) == mHead)
                            socket->setMatrix(skin->mData->mBones[i].mTransform.toMatrix());
                    break;
                }
                head->second->addChild(socket);
                for (const auto& path : outfit.mHead)
                    attach(path, socket);
            }
            actor.mRoot->addChild(rig);
            actor.mRoot->addCullCallback(new SceneUtil::LightListCallback);
            mParent.addChild(actor.mRoot);
        }
    };

    InteriorActors::InteriorActors(
        lua_State* lua, std::string_view policy, Resource::ResourceSystem& resources, osg::Group& parent)
        : mImpl(std::make_unique<Impl>(resources, parent))
    {
        StackGuard guard(lua);
        loadText(lua, policy, "actor presentation");
        call(lua, 0, 1);
        mImpl->mSkeleton = asset(field(lua, "Skeleton"));
        lua_rawgetfield(lua, -1, "Textures");
        lua_pushnil(lua);
        while (lua_next(lua, -2))
        {
            resources.getImageManager()->cacheFallback(Path(checkString(lua, -2)), Path(checkString(lua, -1)));
            lua_pop(lua, 1);
        }
        lua_pop(lua, 1);
        mImpl->mHead = Misc::StringUtils::lowerCase(field(lua, "HeadBone"));
        auto& files = *resources.getNifFileManager();
        mImpl->mIdle.load(files.get(asset(field(lua, "Idle"))));
        mImpl->mWalk.load(files.get(asset(field(lua, "Walk"))));
        lua_rawgetfield(lua, -1, "Outfits");
        lua_pushnil(lua);
        while (lua_next(lua, -2))
        {
            mImpl->mOutfits.emplace(checkString(lua, -2), Outfit{ parts(lua, "Body"), parts(lua, "Head") });
            lua_pop(lua, 1);
        }
    }

    InteriorActors::~InteriorActors() = default;

    void InteriorActors::update(const LuaV2::World& replica, std::string_view cell, std::string_view local, float dt)
    {
        auto& view = *mImpl;
        std::set<std::string_view> visible;
        for (const auto& [id, node] : replica.actors())
        {
            const auto& state = node->mState;
            if (id == local || state.mParent != cell || state.mAttributes.contains("Disabled"))
                continue;
            const auto ref = state.mAttributes.find("ReferenceId");
            const auto* key = ref == state.mAttributes.end() ? nullptr : std::get_if<std::string>(&ref->second);
            if (!key && state.mKind != LuaV2::Kind::Actor)
                continue;
            const auto outfit = view.mOutfits.find(key ? *key : "Player");
            if (outfit == view.mOutfits.end())
                continue;
            visible.insert(id);
            auto [it, added] = view.mActors.try_emplace(id);
            auto& actor = it->second;
            if (added)
                view.create(actor, outfit->second);
            const auto& p = state.mPosition;
            const osg::Vec3d feet(p.mX, p.mY, p.mZ);
            if (!added && (actor.mRoot->getPosition() - feet).length2() > 0.01)
                actor.mWalking = 0.12f;
            else
                actor.mWalking -= dt;
            actor.mRoot->setPosition(feet);
            actor.mRoot->setAttitude(osg::Quat(-state.mRotation.mZ, osg::Vec3d(0, 0, 1)));
            actor.mTime += dt;
            (actor.mWalking > 0 ? view.mWalk : view.mIdle).apply(actor.mBones, actor.mTime);
        }
        std::erase_if(view.mActors, [&](const auto& entry) {
            if (visible.contains(entry.first))
                return false;
            view.mParent.removeChild(entry.second.mRoot);
            return true;
        });
    }
}
