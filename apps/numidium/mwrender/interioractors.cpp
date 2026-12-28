#include "interioractors.hpp"

#include <components/debug/debuglog.hpp>
#include <components/lua/binding.hpp>
#include <components/luav2/recordcatalog.hpp>
#include <components/luav2/world.hpp>
#include <components/misc/convert.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/misc/strings/lower.hpp>
#include <components/nif/animation.hpp>
#include <components/nif/egm.hpp>
#include <components/nif/node.hpp>
#include <components/resource/imagemanager.hpp>
#include <components/resource/niffilemanager.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/resource/scenemanager.hpp>
#include <components/sceneutil/lightmanager.hpp>
#include <components/sceneutil/riggeometry.hpp>
#include <components/sceneutil/skeleton.hpp>
#include <components/vfs/manager.hpp>

#include <osg/MatrixTransform>
#include <osg/PositionAttitudeTransform>

#include <map>
#include <set>

namespace MWRender
{
    namespace
    {
        using namespace LuaUtil::Binding;
        using Path = VFS::Path::Normalized;
        using Bones = std::map<std::string, osg::MatrixTransform*>;
        using Outfit = std::vector<Render::Attachment>;

        // Change only this actor's neutral vertices. The cached mesh and all other
        // instances retain the original bind geometry and shared skin weights.
        struct ShapeVisitor final : osg::NodeVisitor
        {
            ShapeVisitor(std::vector<osg::Vec3f> offsets, std::istream* topology)
                : osg::NodeVisitor(TRAVERSE_ALL_CHILDREN)
                , mOffsets(std::move(offsets))
                , mTopology(topology)
            {
            }
            std::vector<osg::Vec3f> mOffsets;
            std::istream* mTopology;
            bool mApplied = false;

            void apply(osg::Drawable& drawable) override
            {
                auto* rig = dynamic_cast<SceneUtil::RigGeometry*>(&drawable);
                if (mApplied)
                    return;
                auto* source = rig ? rig->getSourceGeometry().get() : drawable.asGeometry();
                if (!source)
                    return;
                auto* positions = dynamic_cast<const osg::Vec3Array*>(source->getVertexArray());
                if (!positions
                    || (positions->size() != mOffsets.size()
                        && (!mTopology || !Nif::matchesNeutralMesh(*mTopology, *positions, mOffsets.size()))))
                    return;
                osg::ref_ptr<osg::Vec3Array> vertices = new osg::Vec3Array(positions->begin(), positions->end());
                Render::applyMorph(*vertices, mOffsets, 1.f);
                if (rig)
                {
                    osg::ref_ptr<osg::Geometry> geometry = new osg::Geometry(*source, osg::CopyOp::SHALLOW_COPY);
                    geometry->setVertexArray(vertices);
                    rig->setSourceGeometry(geometry);
                }
                else
                    source->setVertexArray(vertices);
                mApplied = true;
            }
        };

        std::vector<float> weights(const LuaV2::RecordDefinition& record, std::string_view field)
        {
            std::vector<float> result;
            if (auto it = record.mArrays.find(field); it != record.mArrays.end())
                for (const auto& value : it->second)
                    if (const auto* weight = std::get_if<double>(&value))
                        result.push_back(static_cast<float>(*weight));
            return result;
        }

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
        std::map<Path, Path> mMorphs;
        std::vector<Render::Joint> mJoints;
        Nif::ActorClip mIdle;
        Nif::ActorClip mWalk;
        std::map<std::string, Outfit> mOutfits;
        std::map<std::string, Actor> mActors;

        Impl(Resource::ResourceSystem& resources, osg::Group& parent)
            : mResources(resources)
            , mParent(parent)
        {
        }

        Outfit describe(lua_State* lua, const std::string& head) const
        {
            Outfit result;
            for (const auto& model : parts(lua, "Body"))
                result.push_back({ std::string(model.value()), {}, glm::mat4(1.f) });
            const auto faces = parts(lua, "Head");
            if (faces.empty())
                return result;
            glm::mat4 offset(1.f);
            // Rigid attachments share the neutral face mesh's local coordinate system.
            const auto face = mResources.getNifFileManager()->get(faces.front());
            for (const auto& record : face->mRecords)
            {
                const auto* skin = dynamic_cast<const Nif::NiSkinInstance*>(record.get());
                if (!skin || skin->mData.empty())
                    continue;
                for (size_t i = 0; i < skin->mBones.size() && i < skin->mData->mBones.size(); ++i)
                    if (!skin->mBones[i].empty() && Misc::StringUtils::lowerCase(skin->mBones[i]->mName) == head)
                        offset = skin->mData->mBones[i].mTransform.matrix();
                break;
            }
            for (const auto& model : faces)
                result.push_back({ std::string(model.value()), head, offset });
            return result;
        }

        void shape(osg::ref_ptr<osg::Node>& instance, const Path& path, const LuaV2::RecordDefinition& record)
        {
            auto file = mMorphs.find(path);
            if (file == mMorphs.end() || !mResources.getVFS()->exists(file->second))
                return;
            auto symmetric = weights(record, "SymmetricShapeWeights");
            auto asymmetric = weights(record, "AsymmetricShapeWeights");
            if (symmetric.empty() && asymmetric.empty())
                return;
            try
            {
                auto input = mResources.getVFS()->get(file->second);
                std::string tri(file->second.value());
                const auto extension = tri.rfind('.');
                if (extension != std::string::npos)
                    tri.replace(extension, std::string::npos, ".tri");
                const Path topology(tri);
                auto metadata = mResources.getVFS()->exists(topology) ? mResources.getVFS()->get(topology) : nullptr;
                ShapeVisitor visitor(Nif::readEgm(*input, symmetric, asymmetric), metadata.get());
                osg::ref_ptr<osg::Node> copy
                    = osg::clone(instance.get(), osg::CopyOp::DEEP_COPY_NODES | osg::CopyOp::DEEP_COPY_DRAWABLES);
                copy->accept(visitor);
                if (visitor.mApplied)
                {
                    instance = std::move(copy);
                    Log(Debug::Verbose) << "Actor morph " << record.mId << " " << file->second.value() << " vertices "
                                        << visitor.mOffsets.size();
                }
                else
                    Log(Debug::Warning) << "No matching mesh for " << file->second.value();
            }
            catch (const std::exception& error)
            {
                Log(Debug::Warning) << "Skipping " << file->second.value() << ": " << error.what();
            }
        }

        void create(Actor& actor, const Outfit& outfit, const LuaV2::RecordDefinition* record)
        {
            auto* models = mResources.getSceneManager();
            osg::ref_ptr<SceneUtil::Skeleton> rig = new SceneUtil::Skeleton;
            std::vector<osg::MatrixTransform*> nodes;
            for (const auto& joint : mJoints)
            {
                osg::ref_ptr<osg::MatrixTransform> node = new osg::MatrixTransform(Misc::Convert::toOsg(joint.mBind));
                node->setDataVariance(osg::Object::DYNAMIC);
                node->setName(joint.mName);
                osg::Group* parent
                    = joint.mParent == Render::NoParent ? static_cast<osg::Group*>(rig.get()) : nodes[joint.mParent];
                parent->addChild(node);
                nodes.push_back(node);
                actor.mBones.emplace(Misc::StringUtils::lowerCase(joint.mName), node.get());
            }
            rig->setActive(SceneUtil::Skeleton::Active);
            // Keep the material hierarchy of each skin, but remove its private
            // skeleton wrapper so geometry binds to the animated bones above.
            for (const auto& attachment : outfit)
            {
                Path path(attachment.mModel);
                auto part = models->getInstance(path);
                if (record)
                    shape(part, path, *record);
                if (auto* skin = dynamic_cast<SceneUtil::Skeleton*>(part.get()))
                    rig->addChild(new osg::Group(*skin));
                else if (attachment.mJoint.empty())
                    rig->addChild(part);
                else if (auto bone = actor.mBones.find(attachment.mJoint); bone != actor.mBones.end())
                {
                    osg::ref_ptr<osg::MatrixTransform> socket = new osg::MatrixTransform(Misc::Convert::toOsg(attachment.mOffset));
                    socket->addChild(part);
                    bone->second->addChild(socket);
                }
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
        const auto skeleton = asset(field(lua, "Skeleton"));
        lua_rawgetfield(lua, -1, "Textures");
        lua_pushnil(lua);
        while (lua_next(lua, -2))
        {
            resources.getImageManager()->cacheFallback(Path(checkString(lua, -2)), Path(checkString(lua, -1)));
            lua_pop(lua, 1);
        }
        lua_pop(lua, 1);
        const auto head = Misc::StringUtils::lowerCase(field(lua, "HeadBone"));
        auto& files = *resources.getNifFileManager();
        mImpl->mJoints = Nif::describeSkeleton(*files.get(skeleton));
        mImpl->mIdle.load(files.get(asset(field(lua, "Idle"))));
        mImpl->mWalk.load(files.get(asset(field(lua, "Walk"))));
        lua_rawgetfield(lua, -1, "Morphs");
        if (lua_istable(lua, -1))
        {
            lua_pushnil(lua);
            while (lua_next(lua, -2))
            {
                mImpl->mMorphs.emplace(asset(checkString(lua, -2)), asset(checkString(lua, -1)));
                lua_pop(lua, 1);
            }
        }
        lua_pop(lua, 1);
        lua_rawgetfield(lua, -1, "Outfits");
        lua_pushnil(lua);
        while (lua_next(lua, -2))
        {
            mImpl->mOutfits.emplace(checkString(lua, -2), mImpl->describe(lua, head));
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
            const auto disabled = state.mAttributes.find("Disabled");
            if (id == local || state.mParent != cell
                || (disabled != state.mAttributes.end() && disabled->second == LuaV2::Value(true)))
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
            {
                auto record = std::string_view(state.mRecord);
                if (record.starts_with("record:"))
                    record.remove_prefix(7);
                view.create(actor, outfit->second, replica.mRecords ? replica.mRecords->find(record) : nullptr);
            }
            const auto& p = state.mPosition;
            const osg::Vec3d feet(p.mX, p.mY, p.mZ);
            if (!added && (actor.mRoot->getPosition() - feet).length2() > 0.01)
                actor.mWalking = 0.12f;
            else
                actor.mWalking -= dt;
            actor.mRoot->setPosition(feet);
            actor.mRoot->setAttitude(osg::Quat(-state.mRotation.mZ, osg::Vec3d(0, 0, 1)));
            actor.mTime += dt;
            const auto& clip = actor.mWalking > 0 ? view.mWalk : view.mIdle;
            for (const auto& [name, channel] : clip.mTracks)
                if (const auto bone = actor.mBones.find(name); bone != actor.mBones.end())
                    bone->second->setMatrix(Misc::Convert::toOsg(clip.sample(
                        channel, actor.mTime, Misc::Convert::toGlm(osg::Matrixf(bone->second->getMatrix())))));
        }
        std::erase_if(view.mActors, [&](const auto& entry) {
            if (visible.contains(entry.first))
                return false;
            view.mParent.removeChild(entry.second.mRoot);
            return true;
        });
    }
}
