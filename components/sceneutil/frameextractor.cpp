#include "frameextractor.hpp"

#include "lightmanager.hpp"
#include "material.hpp"
#include "morphgeometry.hpp"
#include "positionattitudetransform.hpp"
#include "riggeometry.hpp"
#include "riggeometryosgaextension.hpp"
#include "skeleton.hpp"
#include "textureimage.hpp"

#include <components/misc/convert.hpp>
#include <components/render/hierarchy.hpp>

#include <osg/AlphaFunc>
#include <osg/BlendFunc>
#include <osg/LOD>
#include <osg/Sequence>
#include <osg/Switch>
#include <osg/TexMat>
#include <osg/Texture2D>
#include <osgParticle/ParticleProcessor>
#include <osgParticle/ParticleSystem>
#include <osgParticle/ParticleSystemUpdater>

#include <glm/geometric.hpp>

#include <algorithm>
#include <cstring>
#include <unordered_map>

namespace SceneUtil
{
    namespace
    {
        using namespace Misc::Convert;

        template <class T>
        void copy(std::vector<T>& out, const osg::Array* source)
        {
            if (!source || source->getTotalDataSize() != sizeof(T) * source->getNumElements())
                return;
            out.resize(source->getNumElements());
            if (!out.empty())
                std::memcpy(out.data(), source->getDataPointer(), source->getTotalDataSize());
        }

        Render::Bounds bounds(const osg::Node& node)
        {
            const auto& sphere = node.getBound();
            return { toGlmDouble(osg::Vec3d(sphere.center())), sphere.radius() };
        }

        std::shared_ptr<Render::Mesh> mesh(const osg::Geometry& source, bool positionsOnly)
        {
            if (!dynamic_cast<const osg::Vec3Array*>(source.getVertexArray()))
                return {};
            auto result = std::make_shared<Render::Mesh>();
            copy(result->mPositions, source.getVertexArray());
            if (!positionsOnly)
            {
                copy(result->mNormals, source.getNormalArray());
                copy(result->mUV, source.getTexCoordArray(0));
                copy(result->mColors, source.getColorArray());
                if (source.getNumVertexAttribArrays() > 7)
                {
                    copy(result->mOrigins, source.getVertexAttribArray(6));
                    copy(result->mAxes, source.getVertexAttribArray(7));
                }
                result->mBounds = bounds(source);
            }
            for (unsigned p = 0; p < source.getNumPrimitiveSets(); ++p)
            {
                const auto& set = *source.getPrimitiveSet(p);
                const bool strip = set.getMode() == GL_TRIANGLE_STRIP;
                if (!strip && set.getMode() != GL_TRIANGLES)
                    continue;
                for (unsigned i = 2; i < set.getNumIndices(); i += strip ? 1 : 3)
                {
                    auto a = set.index(i - 2), b = set.index(i - 1), c = set.index(i);
                    if (a == b || a == c || b == c || std::max({ a, b, c }) >= result->mPositions.size())
                        continue;
                    if (strip && i % 2)
                        std::swap(a, b);
                    result->mIndices.insert(result->mIndices.end(), { a, b, c });
                }
            }
            return result;
        }

        void readSurface(Render::Surface& out, const osg::StateSet& state)
        {
            if (auto* m = dynamic_cast<const Material*>(state.getAttribute(osg::StateAttribute::MATERIAL)))
            {
                auto& colors = out.mColors.emplace();
                colors.mDiffuse = toGlm(m->getDiffuse());
                colors.mAmbient = toGlm(m->getAmbient());
                colors.mEmission = toGlm(m->getEmission());
                colors.mEmission.w = m->getEmissiveMultiplier();
                colors.mSpecular = toGlm(m->getSpecular());
                colors.mSpecular.w = m->getShininess();
                colors.mVertexMode = static_cast<unsigned>(m->getVertexColorMode());
                colors.mDynamic = m->getDataVariance() == osg::Object::DYNAMIC;
            }
            if (auto* a = dynamic_cast<const osg::AlphaFunc*>(state.getAttribute(osg::StateAttribute::ALPHAFUNC)))
            {
                // Translate the comparison to the ordering used by the material shader.
                constexpr unsigned tests[] = { 7, 1, 2, 3, 4, 5, 6, 0 };
                const unsigned op = a->getFunction() - GL_NEVER;
                if (op < std::size(tests))
                    out.mTest = tests[op];
                out.mCutoff = a->getReferenceValue();
            }
            if (const auto* cutoff = state.getUniform("alphaRef"))
            {
                float value;
                if (cutoff->get(value))
                    out.mCutoff = value;
            }
            if (const auto* blend
                = dynamic_cast<const osg::BlendFunc*>(state.getAttribute(osg::StateAttribute::BLENDFUNC)))
                out.mAdditive = blend->getDestinationRGB() == GL_ONE;
            if (auto mode = state.getMode(GL_BLEND); mode != osg::StateAttribute::INHERIT)
                out.mBlend = (mode & osg::StateAttribute::ON) != 0;
            if (const auto* matrix
                = dynamic_cast<const osg::TexMat*>(state.getTextureAttribute(0, osg::StateAttribute::TEXMAT)))
                out.mUV = toGlm(osg::Matrixf(matrix->getMatrix()));
            for (unsigned i = 0; i < state.getTextureAttributeList().size(); ++i)
            {
                const auto* texture
                    = dynamic_cast<const osg::Texture2D*>(state.getTextureAttribute(i, osg::StateAttribute::TEXTURE));
                if (!texture || !texture->getImage())
                    continue;
                const auto& name = texture->getName();
                const auto& pixels = *texture->getImage();
                if (name == "normalMap" || name == "normalHeightMap")
                    out.mNormal = retainTexture(pixels);
                else if (name == "emissiveMap" || name == "glowMap")
                    out.mGlow = retainTexture(pixels);
                else if (i == 0 || name == "diffuseMap")
                    out.mBase = retainTexture(pixels);
            }
        }

        void sampleParticles(osgParticle::ParticleSystem& source, std::vector<Render::Particle>& particles)
        {
            osgParticle::ParticleSystem::ScopedReadLock lock(*source.getReadWriteMutex());
            particles.clear();
            const bool fixed = source.getParticleAlignment() == osgParticle::ParticleSystem::FIXED;
            for (int i = 0; i < source.numParticles(); ++i)
            {
                const auto& particle = *source.getParticle(i);
                if (!particle.isAlive())
                    continue;
                const auto& p = particle.getPosition();
                const auto& color = particle.getCurrentColor();
                const auto& angle = particle.getAngle();
                const osg::Quat rotation(angle.x(), osg::X_AXIS, angle.y(), osg::Y_AXIS, angle.z(), osg::Z_AXIS);
                const auto x = rotation * source.getAlignVectorX();
                const auto y = rotation * source.getAlignVectorY();
                particles.push_back({ { p.x(), p.y(), p.z(), particle.getCurrentSize() },
                    { color.r(), color.g(), color.b(), color.a() * particle.getCurrentAlpha() },
                    { particle.getSTexCoord(), particle.getTTexCoord(), particle.getSTexTile(),
                        particle.getTTexTile() },
                    { x.x(), x.y(), x.z(), float(fixed) }, { y.x(), y.y(), y.z(), 0.f } });
            }
        }

        struct Binding
        {
            osg::ref_ptr<osg::Node> mSource;
            osg::Group* mGroup = nullptr;
            PositionAttitudeTransform* mPlacement = nullptr;
            std::shared_ptr<const Render::StaticModel> mModel;
            std::uint64_t mFirstId = 0;
            osg::Transform* mTransform = nullptr;
            osg::Switch* mSwitch = nullptr;
            osg::Sequence* mSequence = nullptr;
            osg::LOD* mLOD = nullptr;
            Skeleton* mSkeleton = nullptr;
            LightSource* mLight = nullptr;
            RigGeometry* mRig = nullptr;
            MorphGeometry* mMorph = nullptr;
            osgParticle::ParticleSystem* mParticles = nullptr;
            bool mProcessor = false;
            osg::ref_ptr<osg::Geometry> mGeometry;
            osg::ref_ptr<const osg::StateSet> mState, mMeshState;

            Binding(osg::Node& source, Render::SceneNode& node)
                : mSource(&source)
                , mGroup(source.asGroup())
                , mPlacement(dynamic_cast<PositionAttitudeTransform*>(&source))
                , mTransform(source.asTransform())
                , mSwitch(dynamic_cast<osg::Switch*>(&source))
                , mSequence(dynamic_cast<osg::Sequence*>(&source))
                , mLOD(dynamic_cast<osg::LOD*>(&source))
                , mSkeleton(dynamic_cast<Skeleton*>(&source))
                , mLight(dynamic_cast<LightSource*>(&source))
                , mRig(dynamic_cast<RigGeometry*>(&source))
                , mMorph(dynamic_cast<MorphGeometry*>(&source))
                , mParticles(dynamic_cast<osgParticle::ParticleSystem*>(&source))
                , mProcessor(dynamic_cast<osgParticle::ParticleProcessor*>(&source)
                      || dynamic_cast<osgParticle::ParticleSystemUpdater*>(&source))
            {
                if (mParticles)
                    node.mParticles = std::make_unique<std::vector<Render::Particle>>();
                if (auto* holder = dynamic_cast<RigGeometryHolder*>(&source))
                    mGeometry = holder->getSourceRigGeometry().get();
                else
                    mGeometry = source.asGeometry();
            }

            void bindMesh(Render::SceneNode& node, bool positionsOnly = false)
            {
                if (mRig)
                    node.mMesh = mRig->mesh();
                else if (mMorph)
                    node.mMesh = mMorph->mesh();
                else if (mGeometry)
                    node.mMesh = mesh(*mGeometry, positionsOnly);
                if (!node.mMesh || !(mRig || mMorph))
                    return;
                node.mDeformation = std::make_unique<Render::Deformation>();
                if (mRig)
                    node.mDeformation->mPose.resize(node.mMesh->mSkin->mBones.size());
                if (mMorph)
                    node.mDeformation->mPositions = node.mMesh->mPositions;
            }

            void refresh(Render::SceneNode& node, unsigned frame, unsigned mask)
            {
                node.mMask = mSource->getNodeMask();
                if (!(node.mMask & mask))
                    return;
                if ((mGeometry || mRig || mMorph) && !node.mMesh)
                    bindMesh(node);
                if (mLight)
                    node.mLight = Render::PointLight{ toGlm(mLight->getLight(0)->getDiffuse()), mLight->getRadius() };
                if (mTransform)
                {
                    osg::Matrixd local;
                    mTransform->computeLocalToWorldMatrix(local, nullptr);
                    node.mLocal = toGlmDouble(local);
                    node.mAbsolute = mTransform->getReferenceFrame() != osg::Transform::RELATIVE_RF;
                }
                for (unsigned i = 0; i < node.mChildren.size(); ++i)
                {
                    if (mSwitch)
                        node.mChildren[i].mEnabled = mSwitch->getValue(i);
                    else if (mSequence)
                        node.mChildren[i].mEnabled = mSequence->getValue() == static_cast<int>(i);
                    else if (mLOD)
                        node.mChildren[i].mEnabled
                            = i < mLOD->getNumRanges() && mLOD->getMinRange(i) <= 0 && mLOD->getMaxRange(i) > 0;
                }
                const auto* state = mSource->getStateSet();
                const auto* geomState
                    = mGeometry && mGeometry.get() != mSource.get() ? mGeometry->getStateSet() : nullptr;
                if (state != mState.get() || geomState != mMeshState.get()
                    || (node.mSurface && node.mSurface->animated())
                    || (state && state->getDataVariance() == osg::Object::DYNAMIC))
                {
                    mState = state;
                    mMeshState = geomState;
                    if (state || geomState)
                    {
                        if (!node.mSurface)
                            node.mSurface = std::make_unique<Render::Surface>();
                        auto& surface = *node.mSurface;
                        surface = {};
                        if (state)
                            readSurface(surface, *state);
                        if (geomState)
                            readSurface(surface, *geomState);
                    }
                    else
                        node.mSurface.reset();
                }
                deform(node, frame);
            }

            void deform(Render::SceneNode& node, unsigned frame)
            {
                if (mRig && node.mDeformation)
                    node.mLocal = glm::dmat4(mRig->pose(node.mDeformation->mPose, frame));
                if (mMorph && node.mDeformation)
                    node.mDeformation->morph(*node.mMesh, mMorph->weights());
            }
        };

        // Read only the intersecting branches. A query may run before the first frame, between
        // attachment changes, or with a different terrain LOD from the presented scene.
        template <class Node, class Enter, class Leaf>
        void readBranches(Node& root, unsigned mask, const QueryPages& pages, bool allChildren, Enter enter, Leaf leaf)
        {
            struct Step
            {
                glm::dmat4 mWorld;
                unsigned mNext = 0;
            };
            std::vector<Step> stack;
            std::vector<Node*> path;
            const auto push = [&](Node& source, glm::dmat4 world) {
                if (!(source.getNodeMask() & mask) || !enter(source, world))
                    return;
                if (std::find(path.begin(), path.end(), &source) != path.end())
                    throw std::runtime_error("Cycle in simulation attachments");
                if (const auto* transform = source.asTransform())
                {
                    osg::Matrixd matrix;
                    transform->computeLocalToWorldMatrix(matrix, nullptr);
                    if (transform->getReferenceFrame() != osg::Transform::RELATIVE_RF)
                        world = glm::dmat4(1.);
                    world *= toGlmDouble(matrix);
                }
                path.push_back(&source);
                stack.push_back({ world });
                if (source.asDrawable())
                    leaf(source, path, world, nullptr);
                else if (const auto* pose = dynamic_cast<const PositionAttitudeTransform*>(source.asTransform());
                    pose && pose->staticModel())
                    leaf(source, path, world, pose->staticModel());
            };
            push(root, glm::dmat4(1.));
            while (!path.empty())
            {
                auto& [world, next] = stack.back();
                auto* group = path.back()->asGroup();
                if (path.back() == pages.mBranch)
                {
                    if (next < pages.mRoots.size())
                    {
                        push(*pages.mRoots[next++], world);
                        continue;
                    }
                }
                else if (group && next < group->getNumChildren())
                {
                    const auto index = next++;
                    if (!allChildren)
                    {
                        if (auto* sw = dynamic_cast<const osg::Switch*>(group); sw && !sw->getValue(index))
                            continue;
                        if (auto* seq = dynamic_cast<const osg::Sequence*>(group); seq && seq->getValue() != int(index))
                            continue;
                        if (auto* lod = dynamic_cast<const osg::LOD*>(group);
                            lod && (index >= lod->getNumRanges() || lod->getMinRange(index) > 0
                                || lod->getMaxRange(index) <= 0))
                            continue;
                    }
                    push(*group->getChild(index), world);
                    continue;
                }
                path.pop_back();
                stack.pop_back();
            }
        }
    }

    osg::BoundingBox sceneBounds(const osg::Node& root, unsigned mask, bool uncached)
    {
        osg::BoundingBox result;
        readBranches(root, mask, {}, true, [](const auto&, const auto&) { return true; },
            [&](const osg::Node& source, const auto&, const glm::dmat4& world, const Render::StaticModel* model) {
                osg::BoundingBox box;
                if (model)
                {
                    box.expandBy(Misc::Convert::toOsg(glm::vec3(model->mMin)));
                    box.expandBy(Misc::Convert::toOsg(glm::vec3(model->mMax)));
                }
                else
                {
                    const auto& drawable = *source.asDrawable();
                    box = uncached ? drawable.getInitialBound() : drawable.getBoundingBox();
                    if (uncached)
                        box.expandBy(drawable.computeBoundingBox());
                }
                if (box.valid())
                    for (unsigned i = 0; i < 8; ++i)
                    {
                        const auto corner = Misc::Convert::toGlmDouble(osg::Vec3d(box.corner(i)));
                        result.expandBy(osg::Vec3f(Misc::Convert::toOsg(glm::dvec3(world * glm::dvec4(corner, 1.)))));
                    }
            });
        return result;
    }

    std::vector<SceneHit> querySegment(osg::Node& root, const glm::dvec3& from, const glm::dvec3& to,
        unsigned mask, unsigned frame, const QueryPages& pages)
    {
        const auto ray = to - from;
        const double length2 = glm::dot(ray, ray);
        if (!(length2 > 0.))
            return {};
        const auto overlaps = [&](const osg::Node& source, const glm::dmat4& parent) {
            if (!source.isCullingActive() || &source == pages.mBranch)
                return true;
            const auto sphere = bounds(source);
            if (sphere.mRadius < 0.)
                return true;
            const glm::dvec3 center(parent * glm::dvec4(sphere.mCenter, 1.));
            const auto t = std::clamp(glm::dot(center - from, ray) / length2, 0., 1.);
            const auto diff = from + ray * t - center;
            // Conservative for nonuniform scaling and shear.
            const auto scale2 = glm::dot(parent[0], parent[0]) + glm::dot(parent[1], parent[1])
                + glm::dot(parent[2], parent[2]);
            return glm::dot(diff, diff) <= sphere.mRadius * sphere.mRadius * scale2;
        };
        Render::Hierarchy scene;
        std::vector<std::vector<osg::Node*>> paths;
        const auto append = [&](const auto& path, Render::SceneNode node) {
            paths.push_back(path);
            scene.mRoots.push_back(scene.mNodes.size());
            scene.mNodes.push_back(std::move(node));
        };
        readBranches(root, mask, pages, false, overlaps,
            [&](osg::Node& source, const auto& path, const glm::dmat4& world, const Render::StaticModel* model) {
                if (model)
                {
                    model->mScene.traverse([&](size_t, Render::ScenePath part, const glm::dmat4& local) {
                        if (!part.back()->mMesh)
                            return;
                        Render::SceneNode node;
                        node.mMesh = part.back()->mMesh;
                        if (part.back()->mDeformation)
                            node.mDeformation = std::make_unique<Render::Deformation>(*part.back()->mDeformation);
                        node.mLocal = world * local;
                        append(path, std::move(node));
                    });
                    return;
                }
                Render::SceneNode node;
                Binding binding(source, node);
                binding.bindMesh(node, true);
                if (!node.mMesh || node.mMesh->mIndices.empty())
                    return;
                binding.deform(node, frame);
                node.mLocal = node.mLocal ? world * *node.mLocal : world;
                append(path, std::move(node));
            });

        std::vector<SceneHit> result;
        for (const auto& hit : Render::intersections(scene, from, to))
            result.push_back({ paths[hit.mPath.front()], hit.mPosition, hit.mNormal, hit.mFraction, hit.mFirstVertex });
        return result;
    }

    Render::HierarchySnapshot describeHierarchy(const osg::Node& root)
    {
        // Debug capture also includes masked and inactive children, without copying mesh data.
        Render::HierarchySnapshot result;
        std::unordered_map<const osg::Node*, size_t> index;
        std::vector<const osg::Node*> sources;
        const auto add = [&](const osg::Node& source) {
            const auto [it, added] = index.try_emplace(&source, sources.size());
            if (!added)
                return it->second;
            sources.push_back(&source);
            auto& target = result.mScene.mNodes.emplace_back();
            target.mId = sources.size();
            target.mMask = source.getNodeMask();
            if (const auto* transform = source.asTransform())
            {
                osg::Matrixd local;
                transform->computeLocalToWorldMatrix(local, nullptr);
                target.mLocal = Misc::Convert::toGlmDouble(local);
                target.mAbsolute = transform->getReferenceFrame() != osg::Transform::RELATIVE_RF;
            }
            auto& info = result.mInfo.emplace_back();
            info.mName = source.getName();
            info.mType = source.className();
            if (const auto* state = source.getStateSet())
            {
                info.mBin = state->getBinNumber();
                info.mBinName = state->getBinName();
            }
            if (const auto* callback = source.getUpdateCallback())
                info.mUpdate = callback->className();
            if (const auto* geometry = source.asGeometry())
            {
                info.mPrimitives = geometry->getNumPrimitiveSets();
                if (const auto* vertices = geometry->getVertexArray())
                    info.mVertices = vertices->getNumElements();
            }
            return it->second;
        };
        result.mScene.mRoots.push_back(add(root));
        for (size_t i = 0; i < sources.size(); ++i)
            if (const auto* group = sources[i]->asGroup())
                for (unsigned j = 0; j < group->getNumChildren(); ++j)
                {
                    const auto child = add(*group->getChild(j));
                    result.mScene.mNodes[i].mChildren.push_back({ child });
                }
        // A static model is shared by all placements. Keep it shared in the dump as well.
        std::unordered_map<const Render::StaticModel*, size_t> offsets;
        for (size_t i = 0; i < sources.size(); ++i)
        {
            const auto* pose = dynamic_cast<const PositionAttitudeTransform*>(sources[i]->asTransform());
            const auto* model = pose ? pose->staticModel() : nullptr;
            if (!model)
                continue;
            const auto [it, added] = offsets.try_emplace(model, result.mScene.mNodes.size());
            const auto offset = it->second;
            for (auto rootIndex : model->mScene.mRoots)
                result.mScene.mNodes[i].mChildren.push_back({ offset + rootIndex });
            if (!added)
                continue;
            for (size_t j = 0; j < model->mScene.mNodes.size(); ++j)
            {
                const auto& source = model->mScene.mNodes[j];
                auto& node = result.mScene.mNodes.emplace_back();
                node.mId = result.mScene.mNodes.size();
                node.mLocal = source.mLocal;
                node.mMask = source.mMask;
                for (const auto& edge : source.mChildren)
                    node.mChildren.push_back({ offset + edge.mIndex, edge.mEnabled });
                auto& info = result.mInfo.emplace_back();
                if (j < model->mNames.size())
                    info.mName = model->mNames[j];
                info.mType = source.mMesh ? "Mesh" : "Group";
                if (source.mMesh)
                {
                    info.mVertices = static_cast<unsigned>(source.mMesh->mPositions.size());
                    info.mPrimitives = static_cast<unsigned>(source.mMesh->mIndices.size() / 3);
                }
            }
        }
        return result;
    }

    struct SceneBinding::Impl
    {
        Render::Hierarchy mScene;
        std::vector<osg::ref_ptr<osg::Node>> mRoots;
        std::vector<Binding> mBindings;
        struct NativeRange
        {
            size_t mParent;
            size_t mFirst;
        };
        std::vector<NativeRange> mNative;
        std::unordered_map<const osg::Node*, size_t> mIndex;
        std::uint64_t mNextId = 1;
        bool mDirty = false;
        bool mSimulated = false;
        osg::ref_ptr<osg::FrameStamp> mStamp = new osg::FrameStamp;
        osg::NodeVisitor mClock{ osg::NodeVisitor::CULL_VISITOR, osg::NodeVisitor::TRAVERSE_NONE };

        // Poll attachment slots. Only topology changes require rebuilding the index.
        bool changed() const
        {
            for (size_t i = 0; i < mBindings.size(); ++i)
            {
                const auto* group = mBindings[i].mGroup;
                if (!group)
                    continue;
                const auto& children = mScene.mNodes[i].mChildren;
                const auto& binding = mBindings[i];
                if (binding.mPlacement && binding.mPlacement->presentedModel() != binding.mModel)
                    return true;
                const size_t roots = binding.mModel ? binding.mModel->mScene.mRoots.size() : 0;
                if (group->getNumChildren() + roots != children.size())
                    return true;
                for (unsigned j = 0; j < group->getNumChildren(); ++j)
                    if (mBindings[children[j].mIndex].mSource.get() != group->getChild(j))
                        return true;
            }
            return false;
        }

        void rebuild()
        {
            Impl next;
            next.mScene.mMask = mScene.mMask;
            const auto add = [&](osg::Node& source) {
                const auto [it, added] = next.mIndex.try_emplace(&source, next.mBindings.size());
                if (!added)
                    return it->second;
                auto& node = next.mScene.mNodes.emplace_back();
                if (auto old = mIndex.find(&source); old != mIndex.end())
                {
                    node = std::move(mScene.mNodes[old->second]);
                    node.mChildren.clear();
                    next.mBindings.emplace_back(std::move(mBindings[old->second]));
                }
                else
                {
                    node.mId = mNextId++;
                    next.mBindings.emplace_back(source, node);
                }
                const auto& binding = next.mBindings.back();
                next.mSimulated |= binding.mProcessor || binding.mParticles || binding.mSkeleton;
                return it->second;
            };
            for (const auto& root : mRoots)
                if (root)
                    next.mScene.mRoots.push_back(add(*root));
            for (size_t i = 0; i < next.mBindings.size(); ++i)
                if (auto* group = next.mBindings[i].mGroup)
                    for (unsigned j = 0; j < group->getNumChildren(); ++j)
                    {
                        const auto child = add(*group->getChild(j));
                        next.mScene.mNodes[i].mChildren.push_back({ child });
                    }
            // Append native trees after the compatibility prefix. Only the placement is
            // a simulation object. Meshes and textures remain shared across instances.
            for (size_t i = 0; i < next.mBindings.size(); ++i)
            {
                auto& binding = next.mBindings[i];
                if (!binding.mPlacement)
                    continue;
                auto model = binding.mPlacement->presentedModel();
                if (model != binding.mModel)
                {
                    binding.mModel = model;
                    binding.mFirstId = mNextId;
                    if (model)
                        mNextId += model->mScene.mNodes.size();
                }
                if (!model)
                    continue;
                auto& nodes = next.mScene.mNodes;
                const auto first = nodes.size();
                next.mNative.push_back({ i, first });
                for (const auto root : model->mScene.mRoots)
                    nodes[i].mChildren.push_back({ first + root });
                for (const auto& source : model->mScene.mNodes)
                {
                    auto& target = nodes.emplace_back();
                    target.mId = binding.mFirstId + nodes.size() - first - 1;
                    target.mAttachment = source.mAttachment;
                    target.mAbsolute = source.mAbsolute;
                    target.mMesh = source.mMesh;
                    if (source.mSurface)
                        target.mSurface = std::make_unique<Render::Surface>(*source.mSurface);
                    for (const auto& edge : source.mChildren)
                        target.mChildren.push_back({ first + edge.mIndex, edge.mEnabled });
                }
            }
            mNative = std::move(next.mNative);
            mScene = std::move(next.mScene);
            mBindings = std::move(next.mBindings);
            mIndex = std::move(next.mIndex);
            mSimulated = next.mSimulated;
            mDirty = false;
        }

        void update(unsigned frame, osg::FrameStamp* simulation)
        {
            if (mDirty || changed())
                rebuild();
            for (size_t i = 0; i < mBindings.size(); ++i)
                mBindings[i].refresh(mScene.mNodes[i], frame, mScene.mMask);
            for (auto index : mScene.mRoots)
                mScene.mNodes[index].mBounds = bounds(*mBindings[index].mSource);
            for (const auto& range : mNative)
            {
                const auto& placement = mBindings[range.mParent];
                if (placement.mSource->getNodeMask() & mScene.mMask)
                    placement.mModel->mLastVisible = frame;
                const auto& model = placement.mModel->mScene;
                for (size_t i = 0; i < model.mNodes.size(); ++i)
                {
                    auto& target = mScene.mNodes[range.mFirst + i];
                    const auto& source = model.mNodes[i];
                    target.mLocal = source.mLocal;
                    target.mLight = source.mLight;
                    if (source.mSurface && source.mSurface->animated())
                        *target.mSurface = *source.mSurface;
                    if (source.mParticles)
                    {
                        if (!target.mParticles)
                            target.mParticles = std::make_unique<std::vector<Render::Particle>>();
                        *target.mParticles = *source.mParticles;
                    }
                    if (const auto& streams = model.mNodes[i].mDeformation)
                    {
                        if (!target.mDeformation)
                            target.mDeformation = std::make_unique<Render::Deformation>();
                        *target.mDeformation = *streams;
                    }
                    target.mMask = model.mNodes[i].mMask;
                    const auto& children = model.mNodes[i].mChildren;
                    for (size_t j = 0; j < children.size(); ++j)
                        target.mChildren[j].mEnabled = children[j].mEnabled;
                }
            }
            if (!mSimulated)
                return;
            mClock.setFrameStamp(simulation);
            mClock.setTraversalNumber(frame);
            mScene.traverse([&](size_t index, Render::ScenePath path, const glm::dmat4&) {
                if (index >= mBindings.size())
                    return;
                auto& binding = mBindings[index];
                if (binding.mSkeleton)
                    binding.mSkeleton->markVisible(frame);
                if (binding.mParticles)
                    sampleParticles(*binding.mParticles, *mScene.mNodes[index].mParticles);
                if (simulation && binding.mProcessor)
                {
                    // Only the emitter's simulation callback needs a clock and the authored path.
                    // TRAVERSE_NONE prevents it from visiting children or drawing anything.
                    auto& nodes = mClock.getNodePath();
                    nodes.clear();
                    for (const auto* step : path)
                        nodes.push_back(mBindings[step - mScene.mNodes.data()].mSource.get());
                    binding.mSource->traverse(mClock);
                    nodes.clear();
                }
            });
            mClock.setFrameStamp(nullptr);
        }
    };

    SceneBinding::SceneBinding()
        : mImpl(std::make_unique<Impl>())
    {
    }
    SceneBinding::~SceneBinding() = default;

    void SceneBinding::setRoots(std::span<osg::Group* const> roots, unsigned mask)
    {
        mImpl->mScene.mMask = mask;
        if (std::ranges::equal(roots, mImpl->mRoots, {}, std::identity{}, [](const auto& root) { return root.get(); }))
            return;
        mImpl->mDirty = true;
        mImpl->mRoots.assign(roots.begin(), roots.end());
    }

    void SceneBinding::setRoot(osg::Node& node)
    {
        mImpl->mRoots = { &node };
        mImpl->mDirty = true;
    }

    const Render::Hierarchy& SceneBinding::update(unsigned frame, osg::FrameStamp* simulation)
    {
        mImpl->update(frame, simulation);
        return mImpl->mScene;
    }

    const Render::Hierarchy& SceneBinding::sample(Render::FrameTime time)
    {
        auto& stamp = *mImpl->mStamp;
        stamp.setFrameNumber(time.mFrame);
        stamp.setReferenceTime(time.mReference);
        stamp.setSimulationTime(time.mSimulation);
        return update(time.mFrame, time.mAdvance ? &stamp : nullptr);
    }

    std::shared_ptr<const Render::Hierarchy> SceneBinding::capture(osg::Node& node)
    {
        SceneBinding source;
        source.setRoot(node);
        source.update(0);
        return std::make_shared<Render::Hierarchy>(std::move(source.mImpl->mScene));
    }

    osg::Node* SceneBinding::source(std::size_t index) const
    {
        if (index < mImpl->mBindings.size())
            return mImpl->mBindings[index].mSource.get();
        for (const auto& range : mImpl->mNative)
        {
            const auto& owner = mImpl->mBindings[range.mParent];
            if (index >= range.mFirst && index - range.mFirst < owner.mModel->mScene.mNodes.size())
                return owner.mSource.get();
        }
        return nullptr;
    }

    std::uint64_t SceneBinding::id(const osg::Node* node) const
    {
        auto it = mImpl->mIndex.find(node);
        return it != mImpl->mIndex.end() ? mImpl->mScene.mNodes[it->second].mId : 0;
    }
}
