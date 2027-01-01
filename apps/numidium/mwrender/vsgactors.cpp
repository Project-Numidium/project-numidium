#include "vsgactors.hpp"
#include "vsgbounce.hpp"
#include "vsgmorph.hpp"
#include <components/render/morph.hpp>
#include <components/sceneutil/workqueue.hpp>
#include "vsgpages.hpp"
#include "vsgviews.hpp"

#include "vismask.hpp"
#include "vsgpixels.hpp"

#include <components/debug/debuglog.hpp>
#include <components/render/hierarchy.hpp>
#include <components/resource/imagemanager.hpp>

#include <glm/gtc/matrix_transform.hpp>
#include <vsg/all.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <map>
#include <optional>

#include "actor.vert.hpp"
#include "interior.frag.hpp"
#include "particle.frag.hpp"
#include "particle.vert.hpp"

namespace MWRender
{
    namespace
    {
        // Both variants remain visible to compilation and resource collection.
        // Only record draws for the active one, including in auxiliary views.
        struct PlayerGroup final : vsg::Inherit<vsg::Group, PlayerGroup>
        {
            bool mEnabled = false;

            void traverse(vsg::RecordTraversal& visitor) const override
            {
                if (mEnabled)
                    vsg::Group::traverse(visitor);
            }
        };

        template <class T, class U>
        T matrix(const U& source)
        {
            T result;
            for (int i = 0; i < 4; ++i)
                for (int j = 0; j < 4; ++j)
                    result[i][j] = source[i][j];
            return result;
        }

        template <class T, class U>
        vsg::ref_ptr<T> stream(const std::vector<U>& data, unsigned count, typename T::value_type fallback = {})
        {
            auto array = T::create(count, fallback);
            static_assert(sizeof(U) == sizeof(typename T::value_type));
            if (data.size() == count)
                std::memcpy(array->dataPointer(), data.data(), array->dataSize());
            return array;
        }

        // DescriptorBuffer normally creates one VkBuffer per binding. A landscape contains
        // thousands of small bindings. Reserve aligned slices in VSG's device-local buffers
        // and let its transfer task upload and track each BufferInfo independently.
        class SceneBuffer final : public vsg::Inherit<vsg::DescriptorBuffer, SceneBuffer>
        {
        public:
            SceneBuffer(vsg::ref_ptr<vsg::Data> data, uint32_t binding, VkDescriptorType type)
                : Inherit(data, binding, 0, type)
            {
            }

            void compile(vsg::Context& context) override
            {
                auto& info = *bufferInfoList.front();
                if (!info.buffer && context.transferTask)
                {
                    const auto& limits = context.device->getPhysicalDevice()->getProperties().limits;
                    const bool uniform = descriptorType == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
                    const auto alignment = uniform ? limits.minUniformBufferOffsetAlignment
                                                   : limits.minStorageBufferOffsetAlignment;
                    const auto usage = uniform ? VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT : VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
                    auto slot = context.deviceMemoryBufferPools->reserveBuffer(info.data->dataSize(),
                        std::max<VkDeviceSize>(4, alignment), usage | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                        VK_SHARING_MODE_EXCLUSIVE, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
                    if (slot)
                        info.take(*slot);
                }
                vsg::DescriptorBuffer::compile(context);
            }
        };

        // Geometry can be shared by several bones. Each distinct path is a separate instance.
        struct Part
        {
            std::uint64_t mGroup = 0;
            unsigned mMask = 0;
            bool mHands = false;
            vsg::vec3 mAlbedo{ .5f, .5f, .5f };
            float mSurfaceFlags = 0;
            Render::TexturePtr mPacked;
            bool mCast = true;
            bool mSkinned = false;
            std::unique_ptr<PageInstance> mPage;
            vsg::ref_ptr<vsg::StateSwitch> mBindings;
            Render::TextureFrames mFrames;
            Render::TexturePtr mFixedBase;
            bool mEnvironmentFrames = false;

            void selectTexture(const Render::Surface& surface)
            {
                const auto& current = mEnvironmentFrames ? surface.mEnvironment : surface.mBase;
                for (size_t i = 0; i < mFrames->size(); ++i)
                    mBindings->children[i].mask = vsg::MASK_OFF;
                const auto it = std::find(mFrames->begin(), mFrames->end(), current);
                const size_t frame = it == mFrames->end() ? 0 : it - mFrames->begin();
                mBindings->children[frame].mask = vsg::MASK_ALL;
            }

            vsg::ref_ptr<vsg::MatrixTransform> mRoot;
            vsg::ref_ptr<vsg::mat4Array> mPalette;
            vsg::ref_ptr<vsg::vec3Array> mPositions, mNormals;
            std::unique_ptr<VsgMorph> mEdit;
            vsg::ref_ptr<vsg::vec4Array> mStrandCore;
            vsg::ref_ptr<vsg::vec4Array> mAnimatedMaterial;
            vsg::ref_ptr<vsg::Draw> mSprites;
            vsg::ref_ptr<vsg::vec4Array> mParticles;
            bool mLuminousSprites = false;
            vsg::dsphere mBounds;
            vsg::vec3 mGlow{};
            vsg::vec3 mEmission{};
            bool mSeen = false;

            void update(const glm::dmat4& world, const Render::Deformation* streams)
            {
                mSeen = true;
                if (!mRoot)
                    return;
                if (mPalette && streams && !streams->mPose.empty())
                {
                    bool changed = false;
                    for (size_t i = 0; i < streams->mPose.size(); ++i)
                    {
                        vsg::mat4 pose;
                        for (int column = 0; column < 4; ++column)
                            for (int row = 0; row < 4; ++row)
                                pose[column][row] = streams->mPose[i][column][row];
                        if (pose != (*mPalette)[i])
                        {
                            (*mPalette)[i] = pose;
                            changed = true;
                        }
                    }
                    if (changed)
                        mPalette->dirty();
                }
                if (streams)
                {
                    const auto upload = [](const auto& buffer, const auto& values) {
                        if (buffer && values.size() == buffer->size()
                            && std::memcmp(buffer->dataPointer(), values.data(), buffer->dataSize()) != 0)
                        {
                            std::memcpy(buffer->dataPointer(), values.data(), buffer->dataSize());
                            buffer->dirty();
                        }
                    };
                    upload(mPositions, streams->mPositions);
                    upload(mNormals, streams->mNormals);
                }
                mRoot->matrix = matrix<vsg::dmat4>(world);
            }
        };

        vsg::vec4 color(const glm::vec4& c)
        {
            return { c.r, c.g, c.b, c.a };
        }

        void updateMaterial(
            vsg::vec4Array& data, const Render::Surface& surface, bool colored, float starOpacity, float flags)
        {
            std::array<vsg::vec4, 7> values{};
            // The actor vertex shader consumes two extra UV rows.
            values[5] = vsg::vec4(1, 0, 0, 0);
            values[6] = vsg::vec4(0, 1, 0, 0);
            if (surface.mUV)
            {
                auto transform = vsg::transpose(matrix<vsg::mat4>(*surface.mUV));
                values[5] = transform[0];
                values[6] = transform[1];
            }
            values[0] = values[1] = vsg::vec4(1, 1, 1, 1);
            if (const auto& m = surface.mColors)
            {
                values[0] = color(m->mDiffuse);
                values[1] = color(m->mAmbient);
                values[2] = color(m->mEmission);
                values[3] = color(m->mSpecular);
                if (colored)
                    values[4].w = static_cast<float>(m->mVertexMode);
            }
            values[6].z = static_cast<float>(surface.mFacing);
            // Strand materials use the specular vector for the response and
            // the two auxiliary samplers for the lookup and packed detail.
            if (const auto& strands = surface.mStrands)
            {
                values[3] = vsg::vec4(
                    strands->mTransmission, strands->mHighlight, strands->mWrap, strands->mLayerStrength);
                flags += 128.f;
                if (strands->mLookup)
                    flags += 256.f;
                if (strands->mDetail)
                    flags += 512.f;
            }
            else if (surface.mEnvironment)
                values[3] = color(glm::vec4(surface.mEnvironmentTint, -1.f));
            if (surface.mTest)
            {
                values[4].x = static_cast<float>(*surface.mTest);
                values[4].y = surface.mCutoff.value_or(0.f);
            }
            // Negative values select an unlit, camera-relative star field.
            values[4].z = starOpacity >= 0 ? -1.f - starOpacity : (surface.mNormal ? 1.f : 0.f);
            // Low two bits select vertex colours, the next two describe blending.
            if (surface.mBlend.value_or(false) || starOpacity >= 0)
                values[4].w += surface.mAdditive.value_or(false) || starOpacity >= 0 ? 8.f : 4.f;
            values[4].w += flags;
            if (!std::equal(values.begin(), values.end(), data.begin()))
            {
                std::copy(values.begin(), values.end(), data.begin());
                data.dirty();
            }
        }
    }

    struct VsgActors::Impl
    {
        using Key = std::vector<std::uint64_t>;
        Key mKey;
        std::map<Key, Part> mParts;
        std::map<std::uint64_t, vsg::ref_ptr<vsg::CullGroup>> mBounds;
        bool mGroupByRoot = false;
        vsg::ref_ptr<vsg::Group> mRoot = vsg::Group::create();
        // Share each compiled part with auxiliary views that need just one category.
        vsg::ref_ptr<vsg::Group> mCharacters = vsg::Group::create();
        vsg::ref_ptr<PlayerGroup> mPlayer = PlayerGroup::create();
        vsg::ref_ptr<PlayerGroup> mFirstPerson = PlayerGroup::create();
        bool mPlayerChanged = false;
        std::optional<std::uint64_t> mPlayerId;
        vsg::ref_ptr<vsg::Group> mStaticCasters = vsg::Group::create();
        vsg::ref_ptr<vsg::Group> mObjects = vsg::Group::create();
        vsg::ref_ptr<vsg::DescriptorBuffer> mLights;
        using Images = std::array<vsg::ref_ptr<vsg::ImageInfo>, 4>;
        using MaterialBits = std::array<uint32_t, 7 * 4>;
        using RigidKey = std::pair<MaterialBits, Images>;
        std::map<RigidKey, vsg::ref_ptr<vsg::BindDescriptorSet>> mRigidBindings;
        size_t mReusedBindings = 0;
        vsg::ref_ptr<SceneBuffer> mIdentity
            = SceneBuffer::create(vsg::mat4Array::create(1u), 5, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);
        vsg::ref_ptr<SceneBuffer> mNoWeights
            = SceneBuffer::create(vsg::vec2Array::create(1u, vsg::vec2{}), 6, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);
        vsg::ref_ptr<vsg::PipelineLayout> mLayout;
        vsg::ref_ptr<vsg::BindGraphicsPipeline> mPipelines[3], mParticlePipelines[2];
        vsg::ref_ptr<vsg::PipelineLayout> mParticleLayout;
        std::map<Render::TexturePtr, vsg::ref_ptr<vsg::ImageInfo>> mImages;
        std::unique_ptr<SceneUtil::WorkQueue> mEdits;
        vsg::ref_ptr<vsg::Group> mMorphs = vsg::Group::create();
        bool mComputeMorphs = false;
        bool mHasPreview = false;
        bool mChanged = false;
        std::uint64_t mStarField = 0;
        float mStarOpacity = 0;
        bool mPaging = false;
        bool mIndexed = false;
        std::map<RigidKey, std::shared_ptr<PageMaterial>> mMaterials;
        std::unique_ptr<VsgPages> mPages;
        vsg::ref_ptr<vsg::ImageInfo> mSolid[2];

        Resource::ImageManager* mAssets;
        explicit Impl(vsg::ref_ptr<vsg::vec4Array> lights, Resource::ImageManager* assets)
            : mLights(vsg::DescriptorBuffer::create(lights, 0))
            , mAssets(assets)
        {
            vsg::DescriptorSetLayoutBindings bindings;
            for (uint32_t i = 0; i < 5; ++i)
                bindings.push_back(
                    { i, i < 2 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
                        VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr });
            for (uint32_t i : { 5u, 6u })
                bindings.push_back({ i, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT, nullptr });
            bindings.push_back(
                { 7, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr });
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
                if (blended != 0)
                    configureSceneBlend(*blend, VK_BLEND_FACTOR_SRC_ALPHA,
                        blended == 2 ? VK_BLEND_FACTOR_ONE : VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA);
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

        vsg::ref_ptr<vsg::ImageInfo> image(const Render::TexturePtr& pixels, bool black = false)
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

        vsg::ref_ptr<vsg::StateCommand> binding(Part& part, const Render::Surface& surface,
            vsg::ref_ptr<vsg::vec4Array> material, const std::vector<vsg::vec2>& weights)
        {
            const auto& strands = surface.mStrands;
            const auto& auxiliary = surface.mEnvironment ? surface.mEnvironment : surface.mGlow;
            Images textures{ part.mEdit && part.mEdit->base() ? part.mEdit->base() : image(surface.mBase),
                part.mEdit && part.mEdit->normal() ? part.mEdit->normal() : image(surface.mNormal),
                image(strands ? strands->mLookup : auxiliary, true), image(strands ? strands->mDetail : part.mPacked) };
            // Transforms and vertex streams stay per draw. A palette (including grass and
            // billboard instances) or a mutable uniform makes the descriptor set private.
            vsg::ref_ptr<vsg::BindDescriptorSet>* cached = nullptr;
            if (!part.mEdit && !part.mPalette && !part.mAnimatedMaterial && !surface.mEnvironmentFrames && !surface.mBaseFrames)
            {
                MaterialBits bits;
                static_assert(sizeof(bits) == 7 * sizeof(vsg::vec4));
                std::memcpy(bits.data(), material->dataPointer(), sizeof(bits));
                if (mIndexed && part.mPage && !part.mPage->mBlend)
                {
                    auto& entry = mMaterials[{ bits, textures }];
                    if (!entry)
                    {
                        entry = std::make_shared<PageMaterial>();
                        std::copy(material->begin(), material->end(), entry->mData.begin());
                        entry->mTextures = textures;
                    }
                    else
                        ++mReusedBindings;
                    part.mPage->mMaterial = entry;
                    return {};
                }
                cached = &mRigidBindings[{ bits, textures }];
                if (*cached)
                {
                    ++mReusedBindings;
                    return *cached;
                }
            }
            auto palette = part.mPalette
                ? SceneBuffer::create(part.mPalette, 5, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER)
                : mIdentity;
            auto influences = mNoWeights;
            if (!weights.empty())
            {
                auto data = vsg::vec2Array::create(static_cast<uint32_t>(weights.size()));
                std::copy(weights.begin(), weights.end(), data->begin());
                influences = SceneBuffer::create(data, 6, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);
            }
            vsg::Descriptors descriptors{ mLights, SceneBuffer::create(material, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER),
                vsg::DescriptorImage::create(textures[0], 2), vsg::DescriptorImage::create(textures[1], 3),
                vsg::DescriptorImage::create(textures[2], 4), palette, influences,
                vsg::DescriptorImage::create(textures[3], 7) };
            // Compile the sequence once. Keep in-flight descriptor sets immutable and share
            // the material, palette and influences across every frame of the same draw.
            part.mEnvironmentFrames = bool(surface.mEnvironmentFrames);
            part.mFrames = part.mEnvironmentFrames ? surface.mEnvironmentFrames : surface.mBaseFrames;
            if (part.mFrames && !part.mFrames->empty())
            {
                if (part.mEnvironmentFrames && surface.mBaseFrames)
                    part.mFixedBase = surface.mBase;
                part.mBindings = vsg::StateSwitch::create();
                const unsigned slot = part.mEnvironmentFrames ? 4 : 2;
                for (const auto& frame : *part.mFrames)
                {
                    descriptors[slot] = vsg::DescriptorImage::create(image(frame, part.mEnvironmentFrames), slot);
                    auto command = vsg::BindDescriptorSet::create(
                        VK_PIPELINE_BIND_POINT_GRAPHICS, mLayout.get(), 1, descriptors);
                    part.mBindings->slot = command->slot;
                    part.mBindings->add(vsg::MASK_OFF, command);
                }
                part.selectTexture(surface);
                return part.mBindings;
            }
            auto bind = vsg::BindDescriptorSet::create(VK_PIPELINE_BIND_POINT_GRAPHICS, mLayout.get(), 1, descriptors);
            if (cached)
                *cached = bind;
            return bind;
        }

        void create(Part& part, Render::ScenePath path, bool cast)
        {
            const auto& geom = *path.back()->mMesh;
            if (path.front()->mMask == Mask_Actor || path.front()->mMask == Mask_Player || geom.mSkin)
                part.mSurfaceFlags += 2048.f;
            const auto& bounds = geom.mBounds;
            part.mBounds = vsg::dsphere(bounds.mCenter.x, bounds.mCenter.y, bounds.mCenter.z, bounds.mRadius);
            const auto& skin = geom.mSkin;
            const bool morph = !geom.mMorphs.empty()
                || (path.back()->mDeformation && !path.back()->mDeformation->mPositions.empty());
            if (geom.mIndices.empty())
                return;
            const auto count = static_cast<unsigned>(geom.mPositions.size());
            const bool grass = !geom.mOrigins.empty()
                && std::ranges::any_of(path, [](const auto* node) { return node->mMask == Mask_Groundcover; });
            auto surface = Render::resolveSurface(path);
            if (surface.mGlow && !surface.mStrands)
                part.mGlow = VsgBounce::averageColour(*image(surface.mGlow), 0.f);
            if (surface.mColors)
                part.mEmission = color(surface.mColors->mEmission).xyz * surface.mColors->mEmission.w;
            if (mAssets && surface.mBase && !surface.mBaseFrames && !surface.mStrands)
            {
                const auto& name = surface.mBase->mName;
                part.mPacked = mAssets->materialMap(name);
                if (part.mPacked)
                    part.mSurfaceFlags += 32.f;
                if (!skin && !morph && (grass || (geom.mOrigins.empty() && mAssets->isFoliage(name))))
                    part.mSurfaceFlags += 64.f;
            }
            if (mPages && cast && !skin && !morph && !surface.mBaseFrames && !surface.mEnvironmentFrames
                && !(surface.mColors && surface.mColors->mDynamic) && !geom.mPositions.empty() && geom.mOrigins.empty()
                && geom.mBounds.mRadius >= 0 && !path.back()->mParticles)
            {
                // Only an alpha test that guarantees full coverage can safely
                // promote a blended material to the depth-writing path.
                if (!surface.mAdditive.value_or(false) && (surface.mTest == 2u || surface.mTest == 6u)
                    && surface.mCutoff == 1.f)
                    surface.mBlend = false;
                auto material = vsg::vec4Array::create(7U, vsg::vec4{});
                updateMaterial(*material, surface, !geom.mColors.empty(), -1.f, part.mSurfaceFlags);
                part.mPage = std::make_unique<PageInstance>();
                part.mPage->mBlend
                    = surface.mBlend.value_or(false) ? (surface.mAdditive.value_or(false) ? 2u : 1u) : 0u;
                // A cutout can receive occlusion but can never be an occluder.
                // Camera-facing vertices do not follow the stored model transform.
                part.mPage->mFacing = surface.mFacing != 0;
                part.mPage->mFoliage = (int(part.mSurfaceFlags) & 64) != 0;
                part.mPage->mSolid
                    = !part.mPage->mFoliage && !part.mPage->mBlend && !surface.mTest.value_or(0) && !surface.mFacing;
                part.mPage->mGeometry = path.back()->mMesh;
                if (part.mPage->mSolid && surface.mBase)
                    part.mAlbedo = VsgBounce::averageColour(*image(surface.mBase), .5f);
                part.mPage->mBinding = binding(part, surface, material, {});
                return;
            }
            auto indices = vsg::uintArray::create(static_cast<unsigned>(geom.mIndices.size()));
            std::copy(geom.mIndices.begin(), geom.mIndices.end(), indices->begin());
            part.mSkinned = skin.has_value();
            auto ranges = vsg::uivec2Array::create(count, vsg::uivec2(0, 0));
            unsigned instances = 1;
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
                part.mPalette = vsg::mat4Array::create(std::max(1u, static_cast<unsigned>(skin->mBones.size())));
                part.mPalette->properties.dataVariance = vsg::DYNAMIC_DATA;
            }
            else if (mPaging)
            {
                const auto* origins = &geom.mOrigins;
                const auto* axes = &geom.mAxes;
                if (!origins->empty() && origins->size() == axes->size())
                {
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
                            const auto rotation = glm::angleAxis(-axis.x, glm::vec3(1, 0, 0))
                                * glm::angleAxis(-axis.y, glm::vec3(0, 1, 0))
                                * glm::angleAxis(-axis.z, glm::vec3(0, 0, 1));
                            value = matrix<vsg::mat4>(glm::translate(glm::mat4(1.f), glm::vec3(p))
                                * glm::mat4_cast(rotation) * glm::scale(glm::mat4(1.f), glm::vec3(p.w)));
                        }
                        else
                        {
                            value[0] = vsg::vec4{ p.x, p.y, p.z, p.w };
                            value[1] = vsg::vec4{ axis.x, axis.y, axis.z, 0 };
                        }
                    }
                }
            }
            part.mPositions = stream<vsg::vec3Array>(geom.mPositions, count);
            if (morph)
                part.mPositions->properties.dataVariance = vsg::DYNAMIC_DATA;
            auto draw = vsg::VertexIndexDraw::create();
            auto normals = stream<vsg::vec3Array>(geom.mNormals, count);
            if (path.back()->mDeformation && !path.back()->mDeformation->mNormals.empty())
            {
                normals->properties.dataVariance = vsg::DYNAMIC_DATA;
                part.mNormals = normals;
            }
            draw->assignArrays(vsg::DataList{ part.mPositions, normals,
                stream<vsg::vec4Array>(geom.mColors, count, vsg::vec4(1, 1, 1, 1)),
                stream<vsg::vec2Array>(geom.mUV, count), ranges });
            if (!morph)
                part.mPositions = {};
            draw->assignIndices(indices);
            draw->indexCount = static_cast<uint32_t>(indices->size());
            draw->instanceCount = instances;
            if (const auto& edit = path.back()->mEdit)
            {
                if (!mEdits)
                    mEdits = std::make_unique<SceneUtil::WorkQueue>(1);
                // Replacing a live strand draw can invalidate its compute normal target.
                // Route replacement topology through the existing dynamic vertex stream.
                const bool compute = mComputeMorphs && !(mHasPreview && edit->mAdjustNormals);
                part.mEdit = std::make_unique<VsgMorph>(edit, *draw, surface.mBase, compute);
            }
            auto material = vsg::vec4Array::create(7U, vsg::vec4{});
            const bool stars = path.front()->mId == mStarField;
            if (stars)
                surface.mBlend = surface.mAdditive = true;
            // A whole head of overlapping cards is sorted as one draw. Write the
            // opaque centres first so strands on the far side cannot cover them.
            // Only static strand materials participate. Keep the normal draw for
            // shadow coverage and the translucent fringe.
            part.mRoot = vsg::MatrixTransform::create();
            const bool splitStrands = surface.mStrands && surface.mBlend.value_or(false)
                && !surface.mAdditive.value_or(false)
                && !surface.mBaseFrames && !surface.mEnvironmentFrames && !surface.mUV
                && !(surface.mColors && surface.mColors->mDynamic);
            if (splitStrands)
            {
                part.mSurfaceFlags += 1024.f;
                auto solid = surface;
                solid.mBlend = false;
                auto core = vsg::vec4Array::create(7U, vsg::vec4{});
                if (part.mEdit)
                {
                    part.mStrandCore = core;
                    core->properties.dataVariance = vsg::DYNAMIC_DATA;
                }
                updateMaterial(*core, solid, !geom.mColors.empty(), -1.f, part.mSurfaceFlags);
                auto opaque = vsg::StateGroup::create();
                opaque->add(mPipelines[0]);
                opaque->add(binding(part, solid, core, weights));
                opaque->addChild(draw);
                auto passes = vsg::Switch::create();
                passes->addChild(colorViews, opaque);
                part.mRoot->addChild(passes);
            }
            updateMaterial(*material, surface, !geom.mColors.empty(), stars ? mStarOpacity : -1.f, part.mSurfaceFlags);
            const bool blend = surface.mBlend.value_or(false);
            if (part.mEdit || (!mPaging && !splitStrands && surface.animated()))
            {
                part.mAnimatedMaterial = material;
                material->properties.dataVariance = vsg::DYNAMIC_DATA;
            }
            auto state = vsg::StateGroup::create();
            state->add(mPipelines[blend && surface.mAdditive.value_or(false) ? 2 : blend]);
            state->add(binding(part, surface, material, weights));
            state->addChild(draw);
            const auto& c = geom.mBounds.mCenter;
            const vsg::dsphere sphere(c.x, c.y, c.z, geom.mBounds.mRadius);
            if (mPaging && geom.mBounds.mRadius >= 0)
                part.mRoot->addChild(blend
                        ? vsg::ref_ptr<vsg::Node>(vsg::DepthSorted::create(transparentBin, sphere, state))
                        : vsg::ref_ptr<vsg::Node>(vsg::CullNode::create(sphere, state)));
            else if (blend && !stars)
                part.mRoot->addChild(vsg::DepthSorted::create(transparentBin, vsg::dsphere(0., 0., 0., 100.), state));
            else
                part.mRoot->addChild(state);
        }

        void particles(Part& part, Render::ScenePath path, std::span<const Render::Particle> sprites)
        {
            const auto count = static_cast<unsigned>(sprites.size());
            constexpr unsigned stride = 5;
            if (!part.mParticles || count > part.mParticles->size() / stride)
            {
                const auto surface = Render::resolveSurface(path);
                const bool additive = surface.mAdditive.value_or(false);
                part.mLuminousSprites = additive;
                // Stable instance storage as particles are born and expire.
                const auto capacity = std::bit_ceil(std::max(count, 64u));
                part.mParticles = vsg::vec4Array::create(capacity * stride);
                part.mParticles->properties.dataVariance = vsg::DYNAMIC_DATA;
                vsg::Descriptors descriptors{ mLights,
                    vsg::DescriptorBuffer::create(vsg::vec4Value::create(float(additive), 0.f, 0.f, 0.f), 1),
                    vsg::DescriptorImage::create(image(surface.mBase), 2),
                    vsg::DescriptorBuffer::create(part.mParticles, 5, 0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER) };
                auto state = vsg::StateGroup::create();
                state->add(mParticlePipelines[additive]);
                state->add(vsg::BindDescriptorSet::create(
                    VK_PIPELINE_BIND_POINT_GRAPHICS, mParticleLayout.get(), 1, descriptors));
                part.mSprites = vsg::Draw::create(6, 0, 0, 0);
                state->addChild(part.mSprites);
                part.mRoot = vsg::MatrixTransform::create();
                auto passes = vsg::Switch::create();
                passes->addChild(
                    colorViews, vsg::DepthSorted::create(transparentBin, vsg::dsphere(0., 0., 0., 100.), state));
                part.mRoot->addChild(passes);
                (mGroupByRoot && path.front()->mMask == Mask_Player ? mPlayerChanged : mChanged) = true;
            }
            auto& data = *part.mParticles;
            static_assert(sizeof(Render::Particle) == stride * sizeof(vsg::vec4));
            const unsigned alive = count;
            if (alive)
                std::memcpy(data.dataPointer(), sprites.data(), sprites.size_bytes());
            if (alive && !part.mSprites->instanceCount)
                Log(Debug::Verbose) << "VSG live particles: " << alive
                                    << (path.front()->mMask == Mask_WeatherParticles ? " weather" : "");
            part.mSprites->instanceCount = alive;
            if (alive)
                data.dirty();
        }

        void emit(Render::ScenePath path, const glm::dmat4& world)
        {
            const auto& node = *path.back();
            if (!node.mMesh && !node.mParticles)
                return;
            // Page transforms are recreated on grid refresh. The pager's keyed subtree survives.
            mKey.clear();
            bool hands = false, cast = true;
            for (const auto* entry : path)
            {
                if (!mPaging || path.size() == 1 || entry != path.front())
                    mKey.push_back(entry->mId);
                hands |= entry->mMask == Mask_FirstPerson;
                cast &= entry->mMask != Mask_Billboard && entry->mMask != Mask_Groundcover;
            }
            const bool player = mGroupByRoot && path.front()->mMask == Mask_Player;
            if (player)
            {
                mPlayerId = path.front()->mId;
                (hands ? mFirstPerson : mPlayer)->mEnabled = true;
            }
            auto& changed = player ? mPlayerChanged : mChanged;
            auto [it, inserted] = mParts.try_emplace(mKey);
            auto& part = it->second;
            if (!inserted && (part.mAnimatedMaterial || part.mBindings))
            {
                const auto surface = Render::resolveSurface(path);
                // An independent base flip beneath an animated environment changes
                // the other image binding. Avoid allocating the product of both sequences.
                if (part.mFixedBase && part.mFixedBase != surface.mBase)
                {
                    part = {};
                    inserted = true;
                }
                else
                {
                    if (part.mBindings)
                        part.selectTexture(surface);
                    if (part.mStrandCore)
                    {
                        auto solid = surface;
                        solid.mBlend = false;
                        updateMaterial(*part.mStrandCore, solid, !node.mMesh->mColors.empty(), -1.f, part.mSurfaceFlags);
                    }
                    if (auto& data = part.mAnimatedMaterial)
                        updateMaterial(*data, surface, !node.mMesh->mColors.empty(),
                            path.front()->mId == mStarField ? mStarOpacity : -1.f, part.mSurfaceFlags);
                }
            }
            if (inserted)
            {
                if (node.mMesh)
                    create(part, path, cast);
                changed = true;
            }
            if (node.mParticles)
                particles(part, path, *node.mParticles);
            if (!inserted && part.mMask != path.front()->mMask && part.mMask == Mask_Player)
                mPlayerChanged = true;
            changed |= part.mHands != hands || part.mCast != cast || part.mMask != path.front()->mMask;
            if (part.mPage)
            {
                const auto transform = matrix<vsg::dmat4>(world);
                mChanged |= part.mPage->mTransform != transform;
                part.mPage->mTransform = transform;
                part.mPage->mRegion = path.front()->mId;
            }
            part.mGroup = path.front()->mId;
            part.mMask = path.front()->mMask;
            part.mHands = hands;
            part.mCast = cast;
            if (part.mEdit)
                part.mEdit->update(node.mEdit, *mEdits);
            part.update(world, node.mDeformation.get());
        }

        bool update(const Render::Hierarchy& scene)
        {
            const bool hadPlayer = mPlayerId.has_value();
            mChanged = false;
            mPlayerChanged = false;
            const bool wasFirstPerson = mFirstPerson->mEnabled;
            mPlayerId.reset();
            mPlayer->mEnabled = mFirstPerson->mEnabled = false;
            mReusedBindings = 0;
            for (auto& [key, part] : mParts)
                part.mSeen = false;
            scene.traverse([&](size_t, Render::ScenePath path, const glm::dmat4& world) { emit(path, world); });
            mChanged |= hadPlayer != mPlayerId.has_value();
            if (mPlayerId && wasFirstPerson != mFirstPerson->mEnabled)
                Log(Debug::Verbose) << "VSG player perspective: " << (mFirstPerson->mEnabled ? "first" : "third");
            std::erase_if(mParts, [&](const auto& entry) {
                const auto& part = entry.second;
                if (part.mSeen)
                    return false;
                if (mGroupByRoot && part.mMask == Mask_Player)
                {
                    // Retain at most the other view of this same player. On
                    // reactivation discard obsolete equipment before recording.
                    if (part.mGroup == mPlayerId && !(part.mHands ? mFirstPerson : mPlayer)->mEnabled)
                        return false;
                    mPlayerChanged = true;
                }
                else
                    mChanged = true;
                return true;
            });
            if (mEdits && (mPlayerChanged || mChanged))
            {
                mHasPreview = std::ranges::any_of(mParts, [](const auto& entry) { return bool(entry.second.mEdit); });
                mMorphs->children.clear();
                for (const auto& [key, part] : mParts)
                    if (part.mEdit && part.mEdit->commands())
                        mMorphs->addChild(part.mEdit->commands());
            }
            if (mPlayerChanged)
            {
                mPlayer->children.clear();
                mFirstPerson->children.clear();
                for (const auto& [path, part] : mParts)
                    if (part.mMask == Mask_Player && part.mRoot)
                        (part.mHands ? mFirstPerson : mPlayer)->addChild(part.mRoot);
            }
            const auto updateBounds = [&] {
                for (auto index : scene.mRoots)
                {
                    const auto& root = scene.mNodes[index];
                    auto found = mBounds.find(root.mId);
                    if (found == mBounds.end())
                        continue;
                    const auto& bound = root.mBounds;
                    const auto& p = bound.mCenter;
                    found->second->bound = bound.mRadius >= 0
                        ? vsg::dsphere(vsg::dvec3(p.x, p.y, p.z), bound.mRadius * 1.2 + 16.)
                        : vsg::dsphere(0., 0., 0., 1.e12);
                }
            };
            if (!mChanged)
            {
                updateBounds();
                return false;
            }
            mBounds.clear();
            mRoot->children.clear();
            mCharacters->children.clear();
            if (mPlayerId)
                mRoot->addChild(mPlayer);
            mObjects->children.clear();
            if (mPages)
            {
                std::vector<const PageInstance*> placements;
                placements.reserve(mParts.size());
                for (const auto& [key, part] : mParts)
                    if (part.mPage)
                        placements.push_back(part.mPage.get());
                mStaticCasters->children.clear();
                mPages->build(placements, *mRoot, *mStaticCasters, *mObjects);
            }
            size_t skins = 0, morphs = 0, rigid = 0;
            for (auto& [path, part] : mParts)
            {
                if (part.mPage)
                    ++rigid;
                if (!part.mRoot)
                    continue;
                // Cull a live actor and its attachments together. Paged
                // geometry already has individual bounds, previews use a separate camera.
                if (mGroupByRoot && part.mMask == Mask_Player)
                    continue;
                if (mGroupByRoot)
                {
                    auto& group = mBounds[part.mGroup];
                    if (!group)
                    {
                        group = vsg::CullGroup::create();
                        mRoot->addChild(group);
                        const auto mask = part.mMask;
                        auto& category = mask == Mask_Actor ? mCharacters : mObjects;
                        category->addChild(group);
                    }
                    group->addChild(part.mRoot);
                }
                else
                {
                    mRoot->addChild(part.mRoot);
                    // Distant billboards and wind-bent groundcover do not represent
                    // the geometry of a static caster.
                    if (mPaging && part.mCast)
                        mObjects->addChild(part.mRoot);
                }
                if (part.mSkinned)
                    ++skins;
                else if (part.mPositions)
                    ++morphs;
                else
                    ++rigid;
            }
            updateBounds();
            if (mStarField && mBounds.contains(mStarField))
                Log(Debug::Verbose) << "VSG star field parts: " << mBounds.at(mStarField)->children.size();
            std::erase_if(mMaterials, [](const auto& item) { return item.second.use_count() == 1; });
            std::erase_if(mRigidBindings, [](const auto& item) { return item.second->referenceCount() == 1; });
            if (mPaging)
                Log(Debug::Verbose) << "VSG paged material sets: " << mRigidBindings.size() + mMaterials.size()
                                    << " cached, " << mReusedBindings << " reused";
            std::erase_if(mImages, [](const auto& image) { return image.second->referenceCount() == 1; });
            Log(Debug::Verbose) << std::dec << (mPaging ? "VSG paged parts: " : "VSG actor parts: ") << skins
                                << " skins, " << rigid << " rigid, " << morphs << " morphs";
            return true;
        }
    };

    VsgActors::VsgActors(vsg::ref_ptr<vsg::vec4Array> lights, Resource::ImageManager* assets)
        : mImpl(std::make_unique<Impl>(lights, assets))
    {
    }
    VsgActors::~VsgActors() = default;

    void VsgActors::sharePageResources(const VsgActors& source)
    {
        // Seed a cold staging branch with the live branch's compiled, immutable resources.
        if (mImpl->mImages.empty())
            mImpl->mImages = source.mImpl->mImages;
        if (mImpl->mPages && source.mImpl->mPages)
            mImpl->mPages->shareGeometry(*source.mImpl->mPages);
    }

    void VsgActors::enablePaging(vsg::ref_ptr<vsg::Camera> camera, PFN_vkCmdDrawIndexedIndirectCountKHR drawCount)
    {
        mImpl->mIndexed = drawCount != nullptr;
        mImpl->mPages = std::make_unique<VsgPages>(camera, mImpl->mLayout, mImpl->mLights, drawCount);
    }

    void VsgActors::prepare(const AuxiliaryViews& views, unsigned slot)
    {
        if (mImpl->mPages)
            mImpl->mPages->prepare(views, slot);
    }

    vsg::ref_ptr<vsg::Group> VsgActors::compute() const
    {
        return mImpl->mPages ? mImpl->mPages->compute() : mImpl->mMorphs;
    }

    void VsgActors::enableMorphCompute()
    {
        mImpl->mComputeMorphs = true;
    }

    bool VsgActors::update(const Render::Hierarchy& scene, Mode mode, std::uint64_t stars, float opacity)
    {
        mImpl->mPaging = mode == Mode::Pages;
        mImpl->mGroupByRoot = mode == Mode::World;
        mImpl->mStarField = stars;
        mImpl->mStarOpacity = opacity;
        return mImpl->update(scene);
    }

    void VsgActors::gather(VsgBounce& field) const
    {
        for (const auto& [path, part] : mImpl->mParts)
        {
            const auto& page = part.mPage;
            if (!part.mSeen)
                continue;
            if (!page && part.mRoot)
            {
                const auto& world = part.mRoot->matrix;
                const auto scale = static_cast<float>(vsg::length(world[0].xyz));
                if (part.mLuminousSprites && part.mSprites && part.mSprites->instanceCount)
                {
                    // Combine each group of nearby sprites by projected area, including alpha fades.
                    const auto& data = *part.mParticles;
                    for (unsigned first = 0; first < part.mSprites->instanceCount; first += 16)
                    {
                        vsg::vec3 center{}, tint{};
                        float total = 0;
                        for (unsigned i = first; i < std::min(first + 16, part.mSprites->instanceCount); ++i)
                        {
                            const auto& p = data[i * 5];
                            const auto& c = data[i * 5 + 1];
                            const float area = p.w * p.w * std::clamp(c.w, 0.f, 1.f);
                            center += p.xyz * area;
                            tint += c.xyz * area;
                            total += area;
                        }
                        if (total > 0)
                            field.emitter(world * vsg::dvec3(center / total), std::sqrt(total) * scale, tint / total);
                    }
                }
                else if (part.mBounds.radius > 0 && !part.mHands)
                {
                    const auto e
                        = part.mAnimatedMaterial ? (*part.mAnimatedMaterial)[2] : vsg::vec4(part.mEmission, 1.f);
                    const auto brightness = part.mGlow + e.xyz * e.w;
                    if (vsg::dot(brightness, brightness) > .0001f)
                        field.emitter(
                            world * part.mBounds.center, float(part.mBounds.radius) * scale * .6f, brightness);
                }
            }
            if (!page || !page->mSolid)
                continue;
            const auto& bounds = page->mGeometry->mBounds;
            const auto& center = bounds.mCenter;
            BounceMesh mesh;
            mesh.mNative = page->mGeometry;
            mesh.mSphere = vsg::dsphere(center.x, center.y, center.z, bounds.mRadius);
            mesh.mEmission = part.mEmission + part.mGlow;
            mesh.mAlbedo = part.mAlbedo;
            field.geometry(page.get(), mesh, page->mTransform);
        }
    }

    bool VsgActors::playerChanged() const
    {
        return mImpl->mPlayerChanged;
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
    vsg::ref_ptr<vsg::Group> VsgActors::staticCasters() const
    {
        return mImpl->mStaticCasters;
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
