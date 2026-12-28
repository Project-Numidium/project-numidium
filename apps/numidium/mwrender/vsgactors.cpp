#include "vsgactors.hpp"
#include "vsgviews.hpp"

#include "vismask.hpp"
#include "vsgtextures.hpp"
#include <components/misc/convert.hpp>

#include <components/debug/debuglog.hpp>
#include <components/sceneutil/material.hpp>
#include <components/sceneutil/morphgeometry.hpp>
#include <components/sceneutil/riggeometry.hpp>
#include <components/sceneutil/skeleton.hpp>

#include <bit>
#include <osg/AlphaFunc>
#include <osg/BlendFunc>
#include <osg/TexMat>
#include <osg/Texture2D>
#include <osgParticle/ParticleProcessor>
#include <osgParticle/ParticleSystem>
#include <osgParticle/ParticleSystemUpdater>
#include <osgUtil/CullVisitor>
#include <set>
#include <vsg/all.h>

#include <algorithm>
#include <cstring>
#include <map>

#include "actor.vert.hpp"
#include "interior.frag.hpp"
#include "particle.frag.hpp"
#include "particle.vert.hpp"

namespace MWRender
{
    namespace
    {
        // Keep the update traversal, picking and secondary cameras (including equipment previews).
        struct ActorCull final : osg::NodeCallback
        {
            osg::Camera* mMain;
            std::set<osg::Node*> mSimulated;
            explicit ActorCull(osg::Camera& camera)
                : mMain(&camera)
            {
            }
            void operator()(osg::Node* node, osg::NodeVisitor* visitor) override
            {
                auto* cull = visitor->asCullVisitor();
                if (!cull || cull->getCurrentCamera() != mMain || mSimulated.contains(node))
                    traverse(node, visitor);
            }
        };

        // Emitters, operators and updaters advance during cull. Let that
        // traversal through and suppress just their drawables in the main view.
        struct EffectCull final : osg::DrawableCullCallback
        {
            osg::Camera* mMain;
            explicit EffectCull(osg::Camera* main)
                : mMain(main)
            {
            }
            bool cull(osg::NodeVisitor* nv, osg::Drawable*, osg::RenderInfo*) const override
            {
                auto* cull = nv->asCullVisitor();
                return cull && cull->getCurrentCamera() == mMain;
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
            vsg::ref_ptr<vsg::vec4Array> mAnimatedMaterial;
            vsg::ref_ptr<vsg::Draw> mSprites;
            vsg::ref_ptr<vsg::vec4Array> mParticles;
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
                    bool changed = false;
                    for (size_t i = 0; i < mPose.size(); ++i)
                    {
                        const auto pose = matrix<vsg::mat4>(mPose[i]);
                        if (pose != (*mPalette)[i])
                        {
                            (*mPalette)[i] = pose;
                            changed = true;
                        }
                    }
                    if (changed)
                        mPalette->dirty();
                }
                if (auto* morph = dynamic_cast<SceneUtil::MorphGeometry*>(mSource.get()))
                {
                    morph->evaluate(mVertices);
                    if (std::memcmp(mPositions->dataPointer(), mVertices.data(), mPositions->dataSize()) != 0)
                    {
                        std::memcpy(mPositions->dataPointer(), mVertices.data(), mPositions->dataSize());
                        mPositions->dirty();
                    }
                }
                mRoot->matrix = matrix<vsg::dmat4>(world);
            }
        };

        struct Surface
        {
            const SceneUtil::Material* mMaterial = nullptr;
            const osg::TexMat* mTextureMatrix = nullptr;
            const osg::AlphaFunc* mAlpha = nullptr;
            const osg::Image* mBase = nullptr;
            const osg::Image* mNormal = nullptr;
            const osg::Image* mGlow = nullptr;
            bool mBlend = false;
            bool mAdditive = false;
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
                if (const auto* blend
                    = dynamic_cast<const osg::BlendFunc*>(state->getAttribute(osg::StateAttribute::BLENDFUNC)))
                    mAdditive = blend->getDestinationRGB() == GL_ONE;
                if (auto mode = state->getMode(GL_BLEND); mode != osg::StateAttribute::INHERIT)
                    mBlend = (mode & osg::StateAttribute::ON) != 0;
                if (auto* matrix
                    = dynamic_cast<const osg::TexMat*>(state->getTextureAttribute(0, osg::StateAttribute::TEXMAT)))
                    mTextureMatrix = matrix;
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

        void updateMaterial(vsg::vec4Array& data, const Surface& surface, bool colored)
        {
            std::array<vsg::vec4, 7> values{};
            // The actor vertex shader consumes two extra UV rows. NIF effect
            // controllers can replace a StateSet instead of modifying it in place.
            values[5] = vsg::vec4(1, 0, 0, 0);
            values[6] = vsg::vec4(0, 1, 0, 0);
            if (surface.mTextureMatrix)
            {
                auto transform = vsg::transpose(matrix<vsg::mat4>(osg::Matrixf(surface.mTextureMatrix->getMatrix())));
                values[5] = transform[0];
                values[6] = transform[1];
            }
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
            if (!std::equal(values.begin(), values.end(), data.begin()))
            {
                std::copy(values.begin(), values.end(), data.begin());
                data.dirty();
            }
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
        // Share each compiled part with auxiliary views that need just one category.
        vsg::ref_ptr<vsg::Group> mCharacters = vsg::Group::create();
        vsg::ref_ptr<vsg::Group> mPlayer = vsg::Group::create();
        vsg::ref_ptr<vsg::Group> mObjects = vsg::Group::create();
        vsg::ref_ptr<vsg::DescriptorBuffer> mLights;
        vsg::ref_ptr<vsg::PipelineLayout> mLayout;
        vsg::ref_ptr<vsg::BindGraphicsPipeline> mPipelines[3], mParticlePipelines[2];
        vsg::ref_ptr<vsg::PipelineLayout> mParticleLayout;
        osg::ref_ptr<EffectCull> mEffectCull;
        std::set<osg::ref_ptr<osg::Drawable>> mFiltered;
        std::map<osg::ref_ptr<const osg::Image>, vsg::ref_ptr<vsg::ImageInfo>> mImages;
        bool mChanged = false;
        bool mPaging = false;
        bool mFiltersChanged = false;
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
            addShadowStage(stages);
            auto input = vsg::VertexInputState::create();
            constexpr VkFormat formats[] = { VK_FORMAT_R32G32B32_SFLOAT, VK_FORMAT_R32G32B32_SFLOAT,
                VK_FORMAT_R32G32B32A32_SFLOAT, VK_FORMAT_R32G32_SFLOAT, VK_FORMAT_R32G32_UINT };
            constexpr uint32_t strides[] = { 12, 12, 16, 8, 8 };
            for (uint32_t i = 0; i < std::size(formats); ++i)
            {
                input->vertexBindingDescriptions.push_back({ i, strides[i], VK_VERTEX_INPUT_RATE_VERTEX });
                input->vertexAttributeDescriptions.push_back({ i, i, formats[i], 0 });
            }
            const vsg::DescriptorSetLayoutBindings particleBindings{ bindings[0], bindings[2], bindings[5] };
            mParticleLayout = vsg::PipelineLayout::create(
                vsg::DescriptorSetLayouts{ vsg::DescriptorSetLayout::create(particleBindings) },
                mLayout->pushConstantRanges);
            vsg::ShaderStages sprites{ vsg::ShaderStage::create(VK_SHADER_STAGE_VERTEX_BIT, "main",
                                           vsg::ShaderModule::SPIRV(
                                               std::begin(particle_vert), std::end(particle_vert))),
                vsg::ShaderStage::create(VK_SHADER_STAGE_FRAGMENT_BIT, "main",
                    vsg::ShaderModule::SPIRV(std::begin(particle_frag), std::end(particle_frag))) };
            sprites.back()->mask = colorViews;
            for (int blended : { 0, 1, 2 })
            {
                auto raster = vsg::RasterizationState::create();
                raster->cullMode = VK_CULL_MODE_NONE; // mirrored body parts
                auto blend = vsg::ColorBlendState::create();
                blend->configureAttachments(blended != 0);
                if (blended == 2)
                    blend->attachments.front().dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
                auto depth = vsg::DepthStencilState::create();
                depth->depthWriteEnable = !blended;
                auto states = vsg::GraphicsPipelineStates{ input, vsg::InputAssemblyState::create(), raster,
                    vsg::MultisampleState::create(), blend, depth };
                mPipelines[blended]
                    = vsg::BindGraphicsPipeline::create(vsg::GraphicsPipeline::create(mLayout, stages, states));
                if (blended)
                {
                    states[0] = vsg::VertexInputState::create();
                    mParticlePipelines[blended - 1] = vsg::BindGraphicsPipeline::create(
                        vsg::GraphicsPipeline::create(mParticleLayout, sprites, states));
                }
            }
        }

        void clearFilters()
        {
            for (const auto& drawable : mFiltered)
                drawable->removeCullCallback(mEffectCull);
            mFiltered.clear();
        }

        ~Impl() override
        {
            clearFilters();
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
            auto material = vsg::vec4Array::create(7U, vsg::vec4{});
            updateMaterial(*material, surface, geom->getColorArray() != nullptr);
            if (!mPaging
                && (surface.mBlend || surface.mTextureMatrix
                    || (surface.mMaterial && surface.mMaterial->getDataVariance() == osg::Object::DYNAMIC)))
            {
                part.mAnimatedMaterial = material;
                material->properties.dataVariance = vsg::DYNAMIC_DATA;
            }
            vsg::Descriptors descriptors{ mLights, vsg::DescriptorBuffer::create(material, 1),
                vsg::DescriptorImage::create(image(surface.mBase), 2),
                vsg::DescriptorImage::create(image(surface.mNormal), 3),
                vsg::DescriptorImage::create(image(surface.mGlow, true), 4),
                vsg::DescriptorBuffer::create(part.mPalette, 5, 0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER),
                vsg::DescriptorBuffer::create(data, 6, 0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER) };
            auto state = vsg::StateGroup::create();
            state->add(mPipelines[surface.mBlend && surface.mAdditive ? 2 : surface.mBlend]);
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

        void particles(Part& part, osgParticle::ParticleSystem& source)
        {
            osgParticle::ParticleSystem::ScopedReadLock lock(*source.getReadWriteMutex());
            const unsigned count = source.numParticles();
            constexpr unsigned stride = 5;
            if (!part.mParticles || count > part.mParticles->size() / stride)
            {
                Surface surface;
                for (const auto* node : getNodePath())
                    surface.inherit(node->getStateSet());
                // Stable instance storage as particles are born and expire.
                const auto capacity = std::bit_ceil(std::max(count, 64u));
                part.mParticles = vsg::vec4Array::create(capacity * stride);
                part.mParticles->properties.dataVariance = vsg::DYNAMIC_DATA;
                vsg::Descriptors descriptors{ mLights, vsg::DescriptorImage::create(image(surface.mBase), 2),
                    vsg::DescriptorBuffer::create(part.mParticles, 5, 0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER) };
                auto state = vsg::StateGroup::create();
                state->add(mParticlePipelines[surface.mAdditive]);
                state->add(vsg::BindDescriptorSet::create(
                    VK_PIPELINE_BIND_POINT_GRAPHICS, mParticleLayout.get(), 0, descriptors));
                part.mSprites = vsg::Draw::create(6, 0, 0, 0);
                state->addChild(part.mSprites);
                part.mRoot = vsg::MatrixTransform::create();
                part.mRoot->addChild(vsg::DepthSorted::create(10, vsg::dsphere(0., 0., 0., 100.), state));
                mChanged = true;
            }
            const bool fixed = source.getParticleAlignment() == osgParticle::ParticleSystem::FIXED;
            auto& data = *part.mParticles;
            unsigned alive = 0;
            for (unsigned i = 0; i < count; ++i)
            {
                const auto& particle = *source.getParticle(i);
                if (!particle.isAlive())
                    continue;
                const auto& p = particle.getPosition();
                const auto& angle = particle.getAngle();
                const osg::Quat rotation(angle.x(), osg::X_AXIS, angle.y(), osg::Y_AXIS, angle.z(), osg::Z_AXIS);
                const auto x = rotation * source.getAlignVectorX();
                const auto y = rotation * source.getAlignVectorY();
                const unsigned base = stride * alive++;
                data[base] = vsg::vec4(p.x(), p.y(), p.z(), particle.getCurrentSize());
                data[base + 1] = color(particle.getCurrentColor());
                data[base + 1].a *= particle.getCurrentAlpha();
                data[base + 2] = vsg::vec4(
                    particle.getSTexCoord(), particle.getTTexCoord(), particle.getSTexTile(), particle.getTTexTile());
                data[base + 3] = vsg::vec4(x.x(), x.y(), x.z(), float(fixed));
                data[base + 4] = vsg::vec4(y.x(), y.y(), y.z(), 0);
            }
            if (alive && !part.mSprites->instanceCount)
                Log(Debug::Verbose) << "VSG live particles: " << alive;
            part.mSprites->instanceCount = alive;
            if (alive)
                data.dirty();
        }

        // Run just the existing NIF simulation nodes in authored order. They use
        // a cull-type visitor for the frame clock and local-to-world path, but
        // need neither a GL render stage nor traversal of the world camera.
        osg::NodeVisitor mSimulation{ osg::NodeVisitor::CULL_VISITOR, osg::NodeVisitor::TRAVERSE_NONE };

        void apply(osg::Node& node) override
        {
            if (mSimulation.getFrameStamp()
                && (dynamic_cast<osgParticle::ParticleProcessor*>(&node)
                    || dynamic_cast<osgParticle::ParticleSystemUpdater*>(&node)))
            {
                mSimulation.getNodePath() = getNodePath();
                node.traverse(mSimulation);
                mSimulation.getNodePath().clear();
            }
            else
                traverse(node);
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
            if (auto& data = it->second.mAnimatedMaterial; data && !inserted)
            {
                Surface surface;
                for (const auto* node : path)
                    surface.inherit(node->getStateSet());
                auto* geometry = drawable.asGeometry();
                if (auto* rig = dynamic_cast<SceneUtil::RigGeometry*>(&drawable))
                    geometry = rig->getSourceGeometry().get();
                else if (auto* morph = dynamic_cast<SceneUtil::MorphGeometry*>(&drawable))
                    geometry = morph->getSourceGeometry().get();
                if (geometry)
                {
                    surface.inherit(geometry->getStateSet());
                    updateMaterial(*data, surface, geometry->getColorArray() != nullptr);
                }
            }
            if (auto* source = dynamic_cast<osgParticle::ParticleSystem*>(&drawable))
                particles(it->second, *source);
            it->second.update(getNodePath(), getTraversalNumber());
        }

        void apply(osg::Geometry& geometry) override { apply(static_cast<osg::Drawable&>(geometry)); }

        bool update(unsigned frame, osg::FrameStamp* simulation)
        {
            mSimulation.setFrameStamp(simulation);
            mSimulation.setTraversalNumber(frame);
            setTraversalNumber(frame);
            mChanged = false;
            for (auto& [path, part] : mParts)
                part.mSeen = false;
            for (const auto& root : mRoots)
                root->accept(*this);
            const auto removed = std::erase_if(mParts, [](const auto& entry) { return !entry.second.mSeen; });
            if (mFilter && (mFiltersChanged || mChanged || removed))
            {
                mFiltersChanged = false;
                clearFilters();
                auto& simulated = mFilter->mSimulated;
                simulated.clear();
                for (const auto& [path, part] : mParts)
                    if (part.mSprites)
                        simulated.insert(path.front());
                for (const auto& [path, part] : mParts)
                    if (simulated.contains(path.front()) && !part.mSource->getCullCallback()
                        && mFiltered.insert(part.mSource).second)
                        part.mSource->addCullCallback(mEffectCull);
            }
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
            mCharacters->children.clear();
            mPlayer->children.clear();
            mObjects->children.clear();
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
                        const auto mask = path.front()->getNodeMask();
                        auto& category = mask == Mask_Player ? mPlayer : mask == Mask_Actor ? mCharacters : mObjects;
                        category->addChild(group);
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
        impl.clearFilters();
        impl.mFilter = new ActorCull(camera);
        impl.mEffectCull = new EffectCull(&camera);
        impl.mFiltersChanged = true;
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

    bool VsgActors::update(unsigned frame, osg::FrameStamp* simulation)
    {
        return mImpl->update(frame, simulation);
    }
    vsg::ref_ptr<vsg::Group> VsgActors::characters() const
    {
        return mImpl->mCharacters;
    }
    vsg::ref_ptr<vsg::Group> VsgActors::player() const
    {
        return mImpl->mPlayer;
    }
    vsg::ref_ptr<vsg::Group> VsgActors::objects() const
    {
        return mImpl->mObjects;
    }

    vsg::ref_ptr<vsg::Group> VsgActors::root() const
    {
        return mImpl->mRoot;
    }
}
