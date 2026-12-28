#include "vsgactors.hpp"
#include "vsgviews.hpp"

#include "vismask.hpp"
#include "vsgtextures.hpp"
#include <components/misc/convert.hpp>

#include <components/debug/debuglog.hpp>
#include <components/sceneutil/frameextractor.hpp>
#include <components/sceneutil/material.hpp>

#include <bit>
#include <osg/AlphaFunc>
#include <osg/BlendFunc>
#include <osg/TexMat>
#include <osg/Texture2D>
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
            SceneUtil::MeshInstance mMesh;
            vsg::ref_ptr<vsg::MatrixTransform> mRoot;
            vsg::ref_ptr<vsg::mat4Array> mPalette;
            vsg::ref_ptr<vsg::vec3Array> mPositions;
            vsg::ref_ptr<vsg::vec4Array> mAnimatedMaterial;
            vsg::ref_ptr<vsg::Draw> mSprites;
            vsg::ref_ptr<vsg::vec4Array> mParticles;
            bool mSeen = false;

            void update(const osg::NodePath& path, unsigned frame)
            {
                mSeen = true;
                if (!mRoot)
                    return;
                const auto world = mMesh.sample(path, frame);
                if (!mMesh.mPose.empty())
                {
                    bool changed = false;
                    for (size_t i = 0; i < mMesh.mPose.size(); ++i)
                    {
                        vsg::mat4 pose;
                        for (int column = 0; column < 4; ++column)
                            for (int row = 0; row < 4; ++row)
                                pose[column][row] = mMesh.mPose[i][column][row];
                        if (pose != (*mPalette)[i])
                        {
                            (*mPalette)[i] = pose;
                            changed = true;
                        }
                    }
                    if (changed)
                        mPalette->dirty();
                }
                if (mPositions
                    && std::memcmp(mPositions->dataPointer(), mMesh.mVertices.data(), mPositions->dataSize()) != 0)
                {
                    std::memcpy(mPositions->dataPointer(), mMesh.mVertices.data(), mPositions->dataSize());
                    mPositions->dirty();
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

        void updateMaterial(vsg::vec4Array& data, const Surface& surface, bool colored, float starOpacity)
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
            // Negative values select an unlit, camera-relative star field.
            values[4].z = starOpacity >= 0 ? -1.f - starOpacity : (surface.mNormal ? 1.f : 0.f);
            // Low two bits select vertex colours, the next two describe blending.
            if (surface.mBlend)
                values[4].w += surface.mAdditive ? 8.f : 4.f;
            if (!std::equal(values.begin(), values.end(), data.begin()))
            {
                std::copy(values.begin(), values.end(), data.begin());
                data.dirty();
            }
        }
    }

    vsg::ref_ptr<vsg::uintArray> triangleIndices(const osg::Geometry& geom, unsigned count)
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

    struct VsgActors::Impl : SceneUtil::FrameExtractor
    {
        std::map<osg::NodePath, Part> mParts;
        std::map<osg::Node*, vsg::ref_ptr<vsg::CullGroup>> mBounds;
        std::vector<osg::ref_ptr<osg::Group>> mRoots;
        unsigned mMask = ~0u;
        bool mGroupByRoot = false;
        vsg::ref_ptr<vsg::Group> mRoot = vsg::Group::create();
        // Share each compiled part with auxiliary views that need just one category.
        vsg::ref_ptr<vsg::Group> mCharacters = vsg::Group::create();
        vsg::ref_ptr<vsg::Group> mPlayer = vsg::Group::create();
        vsg::ref_ptr<vsg::Group> mFirstPerson = vsg::Group::create();
        vsg::ref_ptr<vsg::Group> mObjects = vsg::Group::create();
        vsg::ref_ptr<vsg::DescriptorBuffer> mLights;
        vsg::ref_ptr<vsg::PipelineLayout> mLayout;
        vsg::ref_ptr<vsg::BindGraphicsPipeline> mPipelines[3], mParticlePipelines[2];
        vsg::ref_ptr<vsg::PipelineLayout> mParticleLayout;
        std::map<osg::ref_ptr<const osg::Image>, vsg::ref_ptr<vsg::ImageInfo>> mImages;
        bool mChanged = false;
        osg::Group* mStarField = nullptr;
        float mStarOpacity = 0;
        bool mPaging = false;
        vsg::ref_ptr<vsg::ImageInfo> mSolid[2];

        explicit Impl(vsg::ref_ptr<vsg::vec4Array> lights)
            : mLights(vsg::DescriptorBuffer::create(lights, 0))
        {
            vsg::DescriptorSetLayoutBindings bindings;
            for (uint32_t i = 0; i < 5; ++i)
                bindings.push_back(
                    { i, i < 2 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
                        VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr });
            for (uint32_t i : { 5u, 6u })
                bindings.push_back({ i, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT, nullptr });
            mLayout = vsg::PipelineLayout::create(
                vsg::DescriptorSetLayouts{ environmentLayout(), vsg::DescriptorSetLayout::create(bindings) },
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
            const vsg::DescriptorSetLayoutBindings particleBindings{ bindings[0], bindings[1], bindings[2],
                bindings[5] };
            mParticleLayout = vsg::PipelineLayout::create(
                vsg::DescriptorSetLayouts{ environmentLayout(), vsg::DescriptorSetLayout::create(particleBindings) },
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

        void create(Part& part, osg::Drawable& drawable, const osg::NodePath& path)
        {
            part.mMesh.bind(drawable);
            const auto* skin = part.mMesh.skin();
            const bool morph = !part.mMesh.mVertices.empty();
            auto* geom = part.mMesh.geometry();
            if (!geom || !dynamic_cast<const osg::Vec3Array*>(geom->getVertexArray()))
                return;
            const unsigned count = geom->getVertexArray()->getNumElements();
            auto indices = triangleIndices(*geom, count);
            if (indices->size() == 0)
                return;
            Surface surface;
            for (const auto* node : path)
                surface.inherit(node->getStateSet());
            surface.inherit(geom->getStateSet());
            auto ranges = vsg::uivec2Array::create(count, vsg::uivec2(0, 0));
            std::vector<vsg::vec2> weights;
            if (skin)
            {
                for (const auto& [influences, vertices] : skin->mInfluences)
                {
                    const auto offset = static_cast<uint32_t>(weights.size());
                    for (const auto& [joint, weight] : influences)
                        if (joint < skin->mBones.size())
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
            part.mPalette = vsg::mat4Array::create(std::max(1u, static_cast<unsigned>(part.mMesh.mPose.size())));
            unsigned instances = 1;
            if (mPaging && geom->getNumVertexAttribArrays() > 7)
            {
                const auto* origins = dynamic_cast<const osg::Vec4Array*>(geom->getVertexAttribArray(6));
                const auto* axes = dynamic_cast<const osg::Vec3Array*>(geom->getVertexAttribArray(7));
                if (origins && axes && !origins->empty() && origins->size() == axes->size())
                {
                    // Both instanced paths share attributes 6/7. Groundcover stores rotation angles.
                    const bool grass = std::ranges::any_of(
                        path, [](const osg::Node* node) { return node->getNodeMask() == Mask_Groundcover; });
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
            if (skin)
                part.mPalette->properties.dataVariance = vsg::DYNAMIC_DATA;
            part.mPositions = stream<vsg::vec3Array>(geom->getVertexArray(), count);
            if (morph)
                part.mPositions->properties.dataVariance = vsg::DYNAMIC_DATA;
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
            const bool stars = path.front() == mStarField;
            if (stars)
                surface.mBlend = surface.mAdditive = true;
            updateMaterial(*material, surface, geom->getColorArray() != nullptr, stars ? mStarOpacity : -1.f);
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
            state->add(vsg::BindDescriptorSet::create(VK_PIPELINE_BIND_POINT_GRAPHICS, mLayout.get(), 1, descriptors));
            state->addChild(draw);
            part.mRoot = vsg::MatrixTransform::create();
            const auto& bound = geom->getBound();
            const auto& c = bound.center();
            const vsg::dsphere sphere(c.x(), c.y(), c.z(), bound.radius());
            if (mPaging && bound.valid())
                part.mRoot->addChild(surface.mBlend
                        ? vsg::ref_ptr<vsg::Node>(vsg::DepthSorted::create(10, sphere, state))
                        : vsg::ref_ptr<vsg::Node>(vsg::CullNode::create(sphere, state)));
            else if (surface.mBlend && !stars)
                part.mRoot->addChild(vsg::DepthSorted::create(10, vsg::dsphere(0., 0., 0., 100.), state));
            else
                part.mRoot->addChild(state);
        }

        void particles(Part& part, const osg::NodePath& path, std::span<const Render::Particle> sprites)
        {
            const auto count = static_cast<unsigned>(sprites.size());
            constexpr unsigned stride = 5;
            if (!part.mParticles || count > part.mParticles->size() / stride)
            {
                Surface surface;
                for (const auto* node : path)
                    surface.inherit(node->getStateSet());
                // Stable instance storage as particles are born and expire.
                const auto capacity = std::bit_ceil(std::max(count, 64u));
                part.mParticles = vsg::vec4Array::create(capacity * stride);
                part.mParticles->properties.dataVariance = vsg::DYNAMIC_DATA;
                vsg::Descriptors descriptors{ mLights,
                    vsg::DescriptorBuffer::create(vsg::vec4Value::create(float(surface.mAdditive), 0.f, 0.f, 0.f), 1),
                    vsg::DescriptorImage::create(image(surface.mBase), 2),
                    vsg::DescriptorBuffer::create(part.mParticles, 5, 0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER) };
                auto state = vsg::StateGroup::create();
                state->add(mParticlePipelines[surface.mAdditive]);
                state->add(vsg::BindDescriptorSet::create(
                    VK_PIPELINE_BIND_POINT_GRAPHICS, mParticleLayout.get(), 1, descriptors));
                part.mSprites = vsg::Draw::create(6, 0, 0, 0);
                state->addChild(part.mSprites);
                part.mRoot = vsg::MatrixTransform::create();
                auto passes = vsg::Switch::create();
                passes->addChild(colorViews, vsg::DepthSorted::create(10, vsg::dsphere(0., 0., 0., 100.), state));
                part.mRoot->addChild(passes);
                mChanged = true;
            }
            auto& data = *part.mParticles;
            static_assert(sizeof(Render::Particle) == stride * sizeof(vsg::vec4));
            const unsigned alive = count;
            if (alive)
                std::memcpy(data.dataPointer(), sprites.data(), sprites.size_bytes());
            if (alive && !part.mSprites->instanceCount)
                Log(Debug::Verbose) << "VSG live particles: " << alive;
            part.mSprites->instanceCount = alive;
            if (alive)
                data.dirty();
        }

        void emit(osg::Drawable& drawable, const osg::NodePath& path, unsigned frame,
            const std::vector<Render::Particle>* sprites) override
        {
            // The page transform is recreated on grid refresh. Its child is keyed by the
            // pager's world center and LOD and remains stable until the contents change.
            auto [it, inserted] = mPaging && path.size() > 1
                ? mParts.try_emplace(osg::NodePath(path.begin() + 1, path.end()))
                : mParts.try_emplace(path);
            if (inserted)
            {
                create(it->second, drawable, path);
                mChanged = true;
            }
            if (auto& data = it->second.mAnimatedMaterial; data && !inserted)
            {
                Surface surface;
                for (const auto* node : path)
                    surface.inherit(node->getStateSet());
                auto* geometry = it->second.mMesh.geometry();
                if (geometry)
                {
                    surface.inherit(geometry->getStateSet());
                    updateMaterial(*data, surface, geometry->getColorArray() != nullptr,
                        path.front() == mStarField ? mStarOpacity : -1.f);
                }
            }
            if (sprites)
                particles(it->second, path, *sprites);
            it->second.update(path, frame);
        }

        bool update(unsigned frame, osg::FrameStamp* simulation)
        {
            mChanged = false;
            for (auto& [path, part] : mParts)
                part.mSeen = false;
            extract(mRoots, mMask, frame, simulation);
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
            mCharacters->children.clear();
            mPlayer->children.clear();
            mFirstPerson->children.clear();
            mObjects->children.clear();
            size_t skins = 0, morphs = 0, rigid = 0;
            for (auto& [path, part] : mParts)
            {
                if (!part.mRoot)
                    continue;
                // Cull a live actor and its attachments together. Paged
                // geometry already has individual bounds, previews use a separate camera.
                if (mGroupByRoot && std::ranges::any_of(path, [](const osg::Node* node) {
                        return node->getNodeMask() == Mask_FirstPerson;
                    }))
                    mFirstPerson->addChild(part.mRoot);
                else if (mGroupByRoot)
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
                {
                    mRoot->addChild(part.mRoot);
                    // Distant billboards and wind-bent groundcover do not represent
                    // the geometry of a static caster.
                    if (mPaging && !std::ranges::any_of(path, [](const osg::Node* node) {
                            const auto mask = node->getNodeMask();
                            return mask == Mask_Billboard || mask == Mask_Groundcover;
                        }))
                        mObjects->addChild(part.mRoot);
                }
                if (!part.mMesh.mPose.empty())
                    ++skins;
                else if (!part.mMesh.mVertices.empty())
                    ++morphs;
                else
                    ++rigid;
            }
            updateBounds();
            if (mStarField && mBounds.contains(mStarField))
                Log(Debug::Verbose) << "VSG star field parts: " << mBounds.at(mStarField)->children.size();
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
        impl.mMask = camera.getCullMask();
        impl.mGroupByRoot = true;
        if (std::ranges::equal(roots, impl.mRoots, {}, std::identity{}, [](const auto& r) { return r.get(); }))
            return;
        impl.mRoots.assign(roots.begin(), roots.end());
    }

    void VsgActors::setStarField(osg::Group* root, float opacity)
    {
        mImpl->mStarField = root;
        mImpl->mStarOpacity = opacity;
    }

    void VsgActors::setPages(std::span<osg::Group* const> roots, unsigned mask)
    {
        mImpl->mPaging = true;
        mImpl->mMask = mask & (Mask_Static | Mask_Groundcover | Mask_Billboard);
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
    vsg::ref_ptr<vsg::Group> VsgActors::firstPerson() const
    {
        return mImpl->mFirstPerson;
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
