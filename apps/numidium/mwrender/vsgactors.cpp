#include "vsgactors.hpp"

#include "vismask.hpp"
#include "vsgtextures.hpp"
#include <components/misc/convert.hpp>

#include <components/debug/debuglog.hpp>
#include <components/sceneutil/material.hpp>
#include <components/sceneutil/morphgeometry.hpp>
#include <components/sceneutil/riggeometry.hpp>
#include <components/sceneutil/skeleton.hpp>

#include <osg/AlphaFunc>
#include <osg/Texture2D>
#include <osgUtil/CullVisitor>
#include <vsg/all.h>

#include <algorithm>
#include <cstring>
#include <map>

#include "actor.vert.hpp"
#include "interior.frag.hpp"

namespace MWRender
{
    namespace
    {
        // Keep the update traversal, picking and secondary cameras (including equipment previews).
        struct ActorCull final : osg::NodeCallback
        {
            osg::Camera* mMain;
            explicit ActorCull(osg::Camera& camera)
                : mMain(&camera)
            {
            }
            void operator()(osg::Node* node, osg::NodeVisitor* visitor) override
            {
                auto* cull = visitor->asCullVisitor();
                if (!cull || cull->getCurrentCamera() != mMain)
                    traverse(node, visitor);
            }
        };

        template <class T, class U>
        T matrix(const U& source)
        {
            T result;
            for (int i = 0; i < 4; ++i)
                for (int j = 0; j < 4; ++j)
                    result[i][j] = source(i, j);
            return result;
        }

        template <class T>
        vsg::ref_ptr<T> stream(const osg::Array* data, unsigned count, typename T::value_type fallback = {})
        {
            auto array = T::create(count, fallback);
            if (data && data->getTotalDataSize() == array->dataSize() && data->getNumElements() == count)
                std::memcpy(array->dataPointer(), data->getDataPointer(), array->dataSize());
            return array;
        }

        // Geometry can be shared by several bones. Each distinct path is a separate instance.
        struct Part
        {
            osg::ref_ptr<osg::Drawable> mSource;
            vsg::ref_ptr<vsg::MatrixTransform> mRoot;
            vsg::ref_ptr<vsg::mat4Array> mPalette;
            vsg::ref_ptr<vsg::vec3Array> mPositions;
            std::vector<osg::Matrixf> mPose;
            std::vector<osg::Vec3f> mVertices;
            bool mSeen = false;

            void update(const osg::NodePath& path, unsigned frame)
            {
                mSeen = true;
                if (!mRoot)
                    return;
                auto world = osg::computeLocalToWorld(path);
                if (auto* rig = dynamic_cast<SceneUtil::RigGeometry*>(mSource.get()))
                {
                    world.preMult(rig->pose(mPose, frame));
                    for (size_t i = 0; i < mPose.size(); ++i)
                        (*mPalette)[i] = matrix<vsg::mat4>(mPose[i]);
                    mPalette->dirty();
                }
                if (auto* morph = dynamic_cast<SceneUtil::MorphGeometry*>(mSource.get()))
                {
                    morph->evaluate(mVertices);
                    std::memcpy(mPositions->dataPointer(), mVertices.data(), mPositions->dataSize());
                    mPositions->dirty();
                }
                mRoot->matrix = matrix<vsg::dmat4>(world);
            }
        };

        struct Surface
        {
            const SceneUtil::Material* mMaterial = nullptr;
            const osg::AlphaFunc* mAlpha = nullptr;
            const osg::Image* mBase = nullptr;
            const osg::Image* mNormal = nullptr;
            const osg::Image* mGlow = nullptr;
            bool mBlend = false;
            float mCutoff = 0;

            void inherit(const osg::StateSet* state)
            {
                if (!state)
                    return;
                if (auto* m
                    = dynamic_cast<const SceneUtil::Material*>(state->getAttribute(osg::StateAttribute::MATERIAL)))
                    mMaterial = m;
                if (auto* a = dynamic_cast<const osg::AlphaFunc*>(state->getAttribute(osg::StateAttribute::ALPHAFUNC)))
                {
                    mAlpha = a;
                    mCutoff = a->getReferenceValue();
                }
                // ShaderVisitor replaces GL alpha testing with a uniform, retaining only the comparison mode.
                if (const auto* cutoff = state->getUniform("alphaRef"))
                    cutoff->get(mCutoff);
                if (auto mode = state->getMode(GL_BLEND); mode != osg::StateAttribute::INHERIT)
                    mBlend = (mode & osg::StateAttribute::ON) != 0;
                for (unsigned i = 0; i < state->getTextureAttributeList().size(); ++i)
                {
                    auto* tex = dynamic_cast<const osg::Texture2D*>(
                        state->getTextureAttribute(i, osg::StateAttribute::TEXTURE));
                    if (!tex || !tex->getImage())
                        continue;
                    const auto& name = tex->getName();
                    if (name == "normalMap" || name == "normalHeightMap")
                        mNormal = tex->getImage();
                    else if (name == "emissiveMap" || name == "glowMap")
                        mGlow = tex->getImage();
                    else if (i == 0 || name == "diffuseMap")
                        mBase = tex->getImage();
                }
            }
        };

        vsg::vec4 color(const osg::Vec4f& c)
        {
            return { c.r(), c.g(), c.b(), c.a() };
        }

        vsg::ref_ptr<vsg::vec4Array> material(const Surface& surface, bool colored)
        {
            auto data = vsg::vec4Array::create(5U, vsg::vec4{});
            auto& values = *data;
            values[0] = values[1] = vsg::vec4(1, 1, 1, 1);
            if (const auto* m = surface.mMaterial)
            {
                values[0] = color(m->getDiffuse());
                values[1] = color(m->getAmbient());
                values[2] = color(m->getEmission());
                values[2].w = m->getEmissiveMultiplier();
                values[3] = color(m->getSpecular());
                values[3].w = m->getShininess();
                if (colored)
                    values[4].w = static_cast<float>(m->getVertexColorMode());
            }
            if (surface.mAlpha)
            {
                // GL_NEVER..GL_ALWAYS and the NIF comparison enum are ordered differently.
                constexpr int tests[] = { 7, 1, 2, 3, 4, 5, 6, 0 };
                const auto op = surface.mAlpha->getFunction() - GL_NEVER;
                if (static_cast<unsigned>(op) < std::size(tests))
                    values[4].x = static_cast<float>(tests[op]);
                values[4].y = surface.mCutoff;
            }
            values[4].z = surface.mNormal ? 1.f : 0.f;
            return data;
        }

        vsg::ref_ptr<vsg::uintArray> triangles(const osg::Geometry& geom, unsigned count)
        {
            std::vector<unsigned> result;
            for (unsigned p = 0; p < geom.getNumPrimitiveSets(); ++p)
            {
                const auto& set = *geom.getPrimitiveSet(p);
                const bool strip = set.getMode() == GL_TRIANGLE_STRIP;
                if (!strip && set.getMode() != GL_TRIANGLES)
                    continue;
                for (unsigned i = 2; i < set.getNumIndices(); i += strip ? 1 : 3)
                {
                    auto a = set.index(i - 2), b = set.index(i - 1), c = set.index(i);
                    if (a == b || a == c || b == c || std::max({ a, b, c }) >= count)
                        continue;
                    if (strip && i % 2)
                        std::swap(a, b);
                    result.insert(result.end(), { a, b, c });
                }
            }
            auto indices = vsg::uintArray::create(static_cast<uint32_t>(result.size()));
            std::copy(result.begin(), result.end(), indices->begin());
            return indices;
        }
    }

    struct VsgActors::Impl : osg::NodeVisitor
    {
        std::map<osg::NodePath, Part> mParts;
        std::map<osg::Node*, vsg::ref_ptr<vsg::CullGroup>> mBounds;
        std::vector<osg::ref_ptr<osg::Group>> mRoots;
        osg::ref_ptr<ActorCull> mFilter;
        vsg::ref_ptr<vsg::Group> mRoot = vsg::Group::create();
        vsg::ref_ptr<vsg::DescriptorBuffer> mLights;
        vsg::ref_ptr<vsg::PipelineLayout> mLayout;
        vsg::ref_ptr<vsg::BindGraphicsPipeline> mPipelines[2];
        std::map<osg::ref_ptr<const osg::Image>, vsg::ref_ptr<vsg::ImageInfo>> mImages;
        bool mChanged = false;
        bool mPaging = false;
        vsg::ref_ptr<vsg::ImageInfo> mSolid[2];

        explicit Impl(vsg::ref_ptr<vsg::vec4Array> lights)
            : osg::NodeVisitor(TRAVERSE_ACTIVE_CHILDREN)
            , mLights(vsg::DescriptorBuffer::create(lights, 0))
        {
            vsg::DescriptorSetLayoutBindings bindings;
            for (uint32_t i = 0; i < 5; ++i)
                bindings.push_back(
                    { i, i < 2 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
                        VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr });
            for (uint32_t i : { 5u, 6u })
                bindings.push_back({ i, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT, nullptr });
            mLayout
                = vsg::PipelineLayout::create(vsg::DescriptorSetLayouts{ vsg::DescriptorSetLayout::create(bindings) },
                    vsg::PushConstantRanges{ { VK_SHADER_STAGE_VERTEX_BIT, 0, 128 } });
            vsg::ShaderStages stages{ vsg::ShaderStage::create(VK_SHADER_STAGE_VERTEX_BIT, "main",
                                          vsg::ShaderModule::SPIRV(std::begin(actor_vert), std::end(actor_vert))),
                vsg::ShaderStage::create(VK_SHADER_STAGE_FRAGMENT_BIT, "main",
                    vsg::ShaderModule::SPIRV(std::begin(interior_frag), std::end(interior_frag))) };
            auto input = vsg::VertexInputState::create();
            constexpr VkFormat formats[] = { VK_FORMAT_R32G32B32_SFLOAT, VK_FORMAT_R32G32B32_SFLOAT,
                VK_FORMAT_R32G32B32A32_SFLOAT, VK_FORMAT_R32G32_SFLOAT, VK_FORMAT_R32G32_UINT };
            constexpr uint32_t strides[] = { 12, 12, 16, 8, 8 };
            for (uint32_t i = 0; i < std::size(formats); ++i)
            {
                input->vertexBindingDescriptions.push_back({ i, strides[i], VK_VERTEX_INPUT_RATE_VERTEX });
                input->vertexAttributeDescriptions.push_back({ i, i, formats[i], 0 });
            }
            for (bool blended : { false, true })
            {
                auto raster = vsg::RasterizationState::create();
                raster->cullMode = VK_CULL_MODE_NONE; // mirrored body parts
                auto blend = vsg::ColorBlendState::create();
                blend->configureAttachments(blended);
                auto depth = vsg::DepthStencilState::create();
                depth->depthWriteEnable = !blended;
                auto states = vsg::GraphicsPipelineStates{ input, vsg::InputAssemblyState::create(), raster,
                    vsg::MultisampleState::create(), blend, depth };
                mPipelines[blended]
                    = vsg::BindGraphicsPipeline::create(vsg::GraphicsPipeline::create(mLayout, stages, states));
            }
        }

        ~Impl() override
        {
            if (mFilter)
                for (auto& root : mRoots)
                    root->removeCullCallback(mFilter);
        }

        vsg::ref_ptr<vsg::ImageInfo> image(const osg::Image* pixels, bool black = false)
        {
            if (!pixels)
            {
                if (mSolid[black])
                    return mSolid[black];
                const uint8_t value = black ? 0 : 255;
                auto data = vsg::ubvec4Array2D::create(1, 1, vsg::ubvec4(value, value, value, 255));
                data->properties.format = VK_FORMAT_R8G8B8A8_UNORM;
                mSolid[black] = vsg::ImageInfo::create(vsg::Sampler::create(), data);
                return mSolid[black];
            }
            auto& result = mImages[pixels];
            if (!result)
            {
                auto data = copyVsgPixels(*pixels);
                auto sampler = vsg::Sampler::create();
                sampler->maxLod = static_cast<float>(data->properties.mipLevels);
                result = vsg::ImageInfo::create(sampler, data);
            }
            return result;
        }

        void create(Part& part, osg::Drawable& drawable)
        {
            part.mSource = &drawable;
            auto* rig = dynamic_cast<SceneUtil::RigGeometry*>(&drawable);
            auto* morph = dynamic_cast<SceneUtil::MorphGeometry*>(&drawable);
            auto* geom = rig ? rig->getSourceGeometry().get()
                : morph      ? morph->getSourceGeometry().get()
                             : drawable.asGeometry();
            if (!geom || !dynamic_cast<const osg::Vec3Array*>(geom->getVertexArray()))
                return;
            const unsigned count = geom->getVertexArray()->getNumElements();
            auto indices = triangles(*geom, count);
            if (indices->size() == 0)
                return;
            Surface surface;
            for (const auto* node : getNodePath())
                surface.inherit(node->getStateSet());
            surface.inherit(geom->getStateSet());
            auto ranges = vsg::uivec2Array::create(count, vsg::uivec2(0, 0));
            std::vector<vsg::vec2> weights;
            if (rig)
            {
                const auto& skin = rig->skin();
                part.mPose.resize(skin.mBones.size());
                for (const auto& [influences, vertices] : skin.mInfluences)
                {
                    const auto offset = static_cast<uint32_t>(weights.size());
                    for (const auto& [joint, weight] : influences)
                        if (joint < skin.mBones.size())
                            weights.emplace_back(static_cast<float>(joint), weight);
                    for (auto vertex : vertices)
                        if (vertex < count)
                            (*ranges)[vertex] = { offset, static_cast<uint32_t>(weights.size()) - offset };
                }
            }
            if (weights.empty())
                weights.emplace_back(0.f, 0.f);
            auto data = vsg::vec2Array::create(static_cast<uint32_t>(weights.size()));
            std::copy(weights.begin(), weights.end(), data->begin());
            part.mPalette = vsg::mat4Array::create(std::max(1u, static_cast<unsigned>(part.mPose.size())));
            unsigned instances = 1;
            if (mPaging && geom->getNumVertexAttribArrays() > 7)
            {
                const auto* origins = dynamic_cast<const osg::Vec4Array*>(geom->getVertexAttribArray(6));
                const auto* axes = dynamic_cast<const osg::Vec3Array*>(geom->getVertexAttribArray(7));
                if (origins && axes && !origins->empty() && origins->size() == axes->size())
                {
                    // Both instanced paths share attributes 6/7. Groundcover stores rotation angles.
                    const bool grass = std::ranges::any_of(
                        getNodePath(), [](const osg::Node* node) { return node->getNodeMask() == Mask_Groundcover; });
                    instances = static_cast<unsigned>(origins->size());
                    part.mPalette = vsg::mat4Array::create(instances);
                    for (auto& range : *ranges)
                        range.x = grass ? 1 : 2;
                    for (unsigned i = 0; i < instances; ++i)
                    {
                        const auto& p = (*origins)[i];
                        const auto& axis = (*axes)[i];
                        auto& value = (*part.mPalette)[i];
                        if (grass)
                        {
                            const float angles[] = { axis.x(), axis.y(), axis.z() };
                            value = matrix<vsg::mat4>(osg::Matrixf::scale(p.w(), p.w(), p.w())
                                * osg::Matrixf(Misc::Convert::makeOsgQuat(angles))
                                * osg::Matrixf::translate(p.x(), p.y(), p.z()));
                        }
                        else
                        {
                            value[0] = vsg::vec4{ p.x(), p.y(), p.z(), p.w() };
                            value[1] = vsg::vec4{ axis.x(), axis.y(), axis.z(), 0 };
                        }
                    }
                }
            }
            if (rig)
                part.mPalette->properties.dataVariance = vsg::DYNAMIC_DATA;
            part.mPositions = stream<vsg::vec3Array>(geom->getVertexArray(), count);
            if (morph)
            {
                part.mVertices.resize(count);
                std::memcpy(
                    part.mVertices.data(), geom->getVertexArray()->getDataPointer(), part.mPositions->dataSize());
                part.mPositions->properties.dataVariance = vsg::DYNAMIC_DATA;
            }
            auto draw = vsg::VertexIndexDraw::create();
            draw->assignArrays(vsg::DataList{ part.mPositions, stream<vsg::vec3Array>(geom->getNormalArray(), count),
                stream<vsg::vec4Array>(geom->getColorArray(), count, vsg::vec4(1, 1, 1, 1)),
                stream<vsg::vec2Array>(geom->getTexCoordArray(0), count), ranges });
            if (!morph)
                part.mPositions = {};
            draw->assignIndices(indices);
            draw->indexCount = static_cast<uint32_t>(indices->size());
            draw->instanceCount = instances;
            vsg::Descriptors descriptors{ mLights,
                vsg::DescriptorBuffer::create(material(surface, geom->getColorArray() != nullptr), 1),
                vsg::DescriptorImage::create(image(surface.mBase), 2),
                vsg::DescriptorImage::create(image(surface.mNormal), 3),
                vsg::DescriptorImage::create(image(surface.mGlow, true), 4),
                vsg::DescriptorBuffer::create(part.mPalette, 5, 0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER),
                vsg::DescriptorBuffer::create(data, 6, 0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER) };
            auto state = vsg::StateGroup::create();
            state->add(mPipelines[surface.mBlend]);
            state->add(vsg::BindDescriptorSet::create(VK_PIPELINE_BIND_POINT_GRAPHICS, mLayout.get(), 0, descriptors));
            state->addChild(draw);
            part.mRoot = vsg::MatrixTransform::create();
            const auto& bound = geom->getBound();
            const auto& c = bound.center();
            const vsg::dsphere sphere(c.x(), c.y(), c.z(), bound.radius());
            if (mPaging && bound.valid())
                part.mRoot->addChild(surface.mBlend
                        ? vsg::ref_ptr<vsg::Node>(vsg::DepthSorted::create(10, sphere, state))
                        : vsg::ref_ptr<vsg::Node>(vsg::CullNode::create(sphere, state)));
            else if (surface.mBlend)
                part.mRoot->addChild(vsg::DepthSorted::create(10, vsg::dsphere(0., 0., 0., 100.), state));
            else
                part.mRoot->addChild(state);
        }

        void apply(osg::Group& group) override
        {
            if (auto* skeleton = dynamic_cast<SceneUtil::Skeleton*>(&group))
                skeleton->markVisible(getTraversalNumber());
            traverse(group);
        }

        void apply(osg::Drawable& drawable) override
        {
            // The page transform is recreated on grid refresh. Its child is keyed by the
            // pager's world center and LOD and remains stable until the contents change.
            const auto& path = getNodePath();
            auto [it, inserted] = mPaging && path.size() > 1
                ? mParts.try_emplace(osg::NodePath(path.begin() + 1, path.end()))
                : mParts.try_emplace(path);
            if (inserted)
            {
                create(it->second, drawable);
                mChanged = true;
            }
            it->second.update(getNodePath(), getTraversalNumber());
        }

        void apply(osg::Geometry& geometry) override { apply(static_cast<osg::Drawable&>(geometry)); }

        bool update(unsigned frame)
        {
            setTraversalNumber(frame);
            mChanged = false;
            for (auto& [path, part] : mParts)
                part.mSeen = false;
            for (const auto& root : mRoots)
                root->accept(*this);
            const auto removed = std::erase_if(mParts, [](const auto& entry) { return !entry.second.mSeen; });
            const auto updateBounds = [&] {
                for (const auto& [node, group] : mBounds)
                {
                    const auto& bound = node->getBound();
                    const auto& p = bound.center();
                    group->bound = bound.valid()
                        ? vsg::dsphere(vsg::dvec3(p.x(), p.y(), p.z()), double(bound.radius()) * 1.2 + 16.)
                        : vsg::dsphere(0., 0., 0., 1.e12);
                }
            };
            if (!mChanged && !removed)
            {
                updateBounds();
                return false;
            }
            mBounds.clear();
            mRoot->children.clear();
            size_t skins = 0, morphs = 0, rigid = 0;
            for (auto& [path, part] : mParts)
            {
                if (!part.mRoot)
                    continue;
                // Cull a live actor and its attachments together. Paged
                // geometry already has individual bounds, previews use a separate camera.
                if (mFilter)
                {
                    auto& group = mBounds[path.front()];
                    if (!group)
                    {
                        group = vsg::CullGroup::create();
                        mRoot->addChild(group);
                    }
                    group->addChild(part.mRoot);
                }
                else
                    mRoot->addChild(part.mRoot);
                if (!part.mPose.empty())
                    ++skins;
                else if (!part.mVertices.empty())
                    ++morphs;
                else
                    ++rigid;
            }
            updateBounds();
            std::erase_if(mImages, [](const auto& image) { return image.second->referenceCount() == 1; });
            Log(Debug::Verbose) << (mPaging ? "VSG paged parts: " : "VSG actor parts: ") << skins << " skins, " << rigid
                                << " rigid, " << morphs << " morphs";
            return true;
        }
    };

    VsgActors::VsgActors(vsg::ref_ptr<vsg::vec4Array> lights)
        : mImpl(std::make_unique<Impl>(lights))
    {
    }
    VsgActors::~VsgActors() = default;

    void VsgActors::setRoots(osg::Camera& camera, std::span<osg::Group* const> roots)
    {
        auto& impl = *mImpl;
        impl.setTraversalMask(camera.getCullMask());
        if (impl.mFilter && impl.mFilter->mMain == &camera
            && std::ranges::equal(roots, impl.mRoots, {}, std::identity{}, [](const auto& r) { return r.get(); }))
            return;
        for (auto& root : impl.mRoots)
            root->removeCullCallback(impl.mFilter);
        impl.mFilter = new ActorCull(camera);
        impl.mRoots.assign(roots.begin(), roots.end());
        for (auto& root : impl.mRoots)
            root->addCullCallback(impl.mFilter);
    }

    void VsgActors::setPages(std::span<osg::Group* const> roots, unsigned mask)
    {
        mImpl->mPaging = true;
        mImpl->setTraversalMask(mask & (Mask_Static | Mask_Groundcover | Mask_Billboard));
        mImpl->mRoots.assign(roots.begin(), roots.end());
    }

    void VsgActors::setPreview(osg::Group& root)
    {
        mImpl->mRoots = { &root };
    }

    bool VsgActors::update(unsigned frame)
    {
        return mImpl->update(frame);
    }
    vsg::ref_ptr<vsg::Group> VsgActors::root() const
    {
        return mImpl->mRoot;
    }
}
