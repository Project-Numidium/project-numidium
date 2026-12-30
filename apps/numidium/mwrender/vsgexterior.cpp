#include "vsgexterior.hpp"
#include "vsgbounce.hpp"
#include <components/misc/streamingprofile.hpp>

#include "vsgviews.hpp"

#include "vismask.hpp"
#include "vsgactors.hpp"
#include "vsgtextures.hpp"
#include "vsgvisibility.hpp"

#include <components/debug/debuglog.hpp>
#include <components/render/hierarchy.hpp>
#include <components/terrain/pagesource.hpp>
#include <components/terrain/quadtreeworld.hpp>
#include <components/terrain/storage.hpp>

#include <vsg/all.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <future>
#include <map>
#include <set>
#include <utility>

#include "atmosphere.frag.hpp"
#include "atmosphere.vert.hpp"
#include "terrain.frag.hpp"
#include "terrain.vert.hpp"

namespace MWRender
{
    namespace
    {
        using Image = vsg::ref_ptr<vsg::ImageInfo>;
        using Pipeline = vsg::ref_ptr<vsg::BindGraphicsPipeline>;

        template <class Array>
        vsg::ref_ptr<Array> vertices(std::span<const std::byte> source, unsigned count)
        {
            auto result = Array::create(count);
            if (source.size() != result->dataSize())
                throw std::runtime_error("Invalid terrain attribute stream");
            std::memcpy(result->dataPointer(), source.data(), result->dataSize());
            return result;
        }

        // The source sky already carries its horizon alpha and texture coordinates.
        // Flatten the small meshes once. Weather and sun changes only update uniforms.
        struct SkyMesh
        {
            // Background covers any gaps in the skydome and the underwater view.
            std::vector<vsg::vec4> mPositions{ { -1, -1, 0, 0 }, { 3, -1, 0, 0 }, { -1, 3, 0, 0 } };
            std::vector<vsg::vec4> mAttributes = std::vector<vsg::vec4>(3);

            void append(const Render::Hierarchy& scene, float layer)
            {
                scene.traverse(
                    [&](size_t, Render::ScenePath path, const glm::dmat4& world) {
                        const auto& mesh = path.back()->mMesh;
                        if (!mesh)
                            return;
                        for (const auto index : mesh->mIndices)
                        {
                            const auto p = world * glm::dvec4(mesh->mPositions[index], 1.);
                            const auto st = index < mesh->mUV.size() ? mesh->mUV[index] : glm::vec2(0.f);
                            const float alpha = index < mesh->mColors.size() ? mesh->mColors[index].a : 1.f;
                            mPositions.emplace_back(float(p.x), float(p.y), float(p.z), layer);
                            mAttributes.emplace_back(st.x, st.y, alpha, 0.f);
                        }
                    },
                    true);
            }

            vsg::ref_ptr<vsg::VertexDraw> draw(const ExteriorFrame& frame, bool clouds)
            {
                if (frame.mAtmosphere && !frame.mUnderwater)
                {
                    append(*frame.mAtmosphere, 1);
                }
                if (frame.mClouds && clouds)
                {
                    const auto& scene = *frame.mClouds;
                    append(scene, 2);
                    if (!frame.mNextCloudMap.empty())
                        append(scene, 3);
                }
                const auto count = static_cast<unsigned>(mPositions.size());
                auto positions = vsg::vec4Array::create(count);
                auto attributes = vsg::vec4Array::create(count);
                std::copy(mPositions.begin(), mPositions.end(), positions->begin());
                std::copy(mAttributes.begin(), mAttributes.end(), attributes->begin());
                auto result = vsg::VertexDraw::create();
                result->assignArrays(vsg::DataList{ positions, attributes });
                result->vertexCount = count;
                result->instanceCount = 1;
                return result;
            }
        };

        constexpr unsigned layersPerPass = 4;

        Image blendMap(std::span<const Terrain::LandLayer> layers)
        {
            const unsigned width = layers.empty() ? 1 : layers.front().mBlend.mWidth;
            const unsigned height = layers.empty() ? 1 : layers.front().mBlend.mHeight;
            auto pixels = vsg::ubvec4Array2D::create(width, height, vsg::ubvec4{});
            pixels->properties.format = VK_FORMAT_R8G8B8A8_UNORM;
            if (layers.empty())
                pixels->begin()->r = 255;
            for (size_t channel = 0; channel < layers.size(); ++channel)
            {
                const auto& mask = layers[channel].mBlend;
                if (mask.mWidth != width || mask.mHeight != height || mask.mPixels.size() != pixels->size())
                    throw std::runtime_error("Invalid blend map dimensions");
                for (size_t i = 0; i < mask.mPixels.size(); ++i)
                    (*pixels)[i][channel] = mask.mPixels[i];
            }
            auto sampler = vsg::Sampler::create();
            sampler->addressModeU = sampler->addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
            return vsg::ImageInfo::create(sampler, pixels);
        }

        template <class Vert, class Frag>
        Pipeline pipeline(vsg::PipelineLayout* layout, const Vert& vert, const Frag& frag, bool land, bool additive)
        {
            vsg::ShaderStages stages{ vsg::ShaderStage::create(VK_SHADER_STAGE_VERTEX_BIT, "main",
                                          vsg::ShaderModule::SPIRV(std::begin(vert), std::end(vert))),
                vsg::ShaderStage::create(
                    VK_SHADER_STAGE_FRAGMENT_BIT, "main", vsg::ShaderModule::SPIRV(std::begin(frag), std::end(frag))) };
            stages.back()->mask = colorViews;
            if (land)
                addMapStage(stages, true);
            auto input = vsg::VertexInputState::create();
            if (land)
            {
                constexpr VkFormat formats[] = { VK_FORMAT_R32G32B32_SFLOAT, VK_FORMAT_R32G32B32_SFLOAT,
                    VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R32G32_SFLOAT };
                constexpr uint32_t strides[] = { 12, 12, 4, 8 };
                for (uint32_t i = 0; i < std::size(formats); ++i)
                {
                    input->vertexBindingDescriptions.push_back({ i, strides[i], VK_VERTEX_INPUT_RATE_VERTEX });
                    input->vertexAttributeDescriptions.push_back({ i, i, formats[i], 0 });
                }
            }
            else
            {
                for (unsigned i = 0; i < 2; ++i)
                {
                    input->vertexBindingDescriptions.push_back({ i, 16, VK_VERTEX_INPUT_RATE_VERTEX });
                    input->vertexAttributeDescriptions.push_back({ i, i, VK_FORMAT_R32G32B32A32_SFLOAT, 0 });
                }
            }
            auto raster = vsg::RasterizationState::create();
            raster->cullMode = VK_CULL_MODE_NONE;
            auto blend = vsg::ColorBlendState::create();
            blend->configureAttachments(true);
            if (land)
            {
                auto& attachment = blend->attachments.front();
                attachment.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
                // Opaque HDR alpha carries reflectivity. Additional terrain layers only add colour.
                attachment.srcAlphaBlendFactor = additive ? VK_BLEND_FACTOR_ZERO : VK_BLEND_FACTOR_ONE;
                attachment.dstAlphaBlendFactor = additive ? VK_BLEND_FACTOR_ONE : VK_BLEND_FACTOR_ZERO;
                attachment.dstColorBlendFactor = additive ? VK_BLEND_FACTOR_ONE : VK_BLEND_FACTOR_ZERO;
            }
            auto depth = vsg::DepthStencilState::create();
            depth->depthCompareOp = additive ? VK_COMPARE_OP_EQUAL : VK_COMPARE_OP_GREATER_OR_EQUAL;
            depth->depthWriteEnable = land && !additive;
            auto states = vsg::GraphicsPipelineStates{ input, vsg::InputAssemblyState::create(), raster,
                vsg::MultisampleState::create(), blend, depth };
            return vsg::BindGraphicsPipeline::create(vsg::GraphicsPipeline::create(layout, stages, states));
        }
    }

    struct VsgExterior::Impl
    {
        VsgTextures mTextures;
        std::unique_ptr<VsgActors> mFront;
        std::unique_ptr<VsgActors> mBack;
        // All auxiliary views retain these groups across a scenery swap.
        vsg::ref_ptr<vsg::Group> mObjects = vsg::Group::create();
        vsg::ref_ptr<vsg::Group> mCasters = vsg::Group::create();
        vsg::ref_ptr<vsg::Group> mStaticCasters = vsg::Group::create();
        vsg::ref_ptr<vsg::Group> mCompute = vsg::Group::create();
        bool mPaging = false;
        bool mImmediate = true;
        bool mRefresh = false;
        vsg::dvec3 mEye{};
        std::future<void> mPending;
        Terrain::QuadTreeWorld* mWorld = nullptr;
        MistGrid mMistGrid{};
        Terrain::PageSource mView;
        // Grid changes rebuild parent transforms even when the stitched terrain mesh is unchanged.
        struct Tile
        {
            vsg::ref_ptr<vsg::Node> mNode;
            BounceMesh mMesh;
            vsg::dmat4 mTransform;
        };
        std::map<std::uint64_t, Tile> mTiles;
        unsigned mMask = 0;
        // LandTile views borrow the current selection. Only copied resource
        // names cross threads. The texture cache outlives the pending task.
        std::map<std::uint64_t, Terrain::LandTile> mStaged;
        std::future<void> mTextureLoad;
        bool mSkyDirty = true;
        bool mDirty = true;
        bool mBorders = false, mDebugChunks = false;
        vsg::ref_ptr<vsg::Group> mRoot = vsg::Group::create();
        vsg::ref_ptr<vsg::Group> mLand = vsg::Group::create();
        vsg::ref_ptr<vsg::Group> mClouds = vsg::Group::create();
        Image mSurfaceMap, mAnimatedMap, mWaveMap;
        Render::TexturePtr mLastFrame, mPendingFrame;
        bool mAnimated = false;
        vsg::ref_ptr<vsg::DescriptorBuffer> mLights;
        vsg::ref_ptr<vsg::PipelineLayout> mLayout, mSkyLayout;
        Pipeline mBase, mAdd, mSurface;
        Image mWhite = blendMap({});
        std::string mCurrent, mNext;
        std::array<std::string_view, 2> mPhases{};
        vsg::vec4 mSunScattering{}, mSkyLight{}, mMoonlight{};
        bool mDrawWater = false, mDrawSky = false, mUnderwater = false;
        vsg::ref_ptr<vsg::vec4Array> mSkyData = vsg::vec4Array::create(15u);
        vsg::ref_ptr<vsg::vec4Array> mWaterData = vsg::vec4Array::create(39u);

        Impl(const VFS::Manager& vfs, vsg::ref_ptr<vsg::vec4Array> lights, Resource::ImageManager* assets)
            : mTextures(vfs)
            , mFront(std::make_unique<VsgActors>(lights, assets))
            , mBack(std::make_unique<VsgActors>(lights, assets))
            , mLights(vsg::DescriptorBuffer::create(lights, 0))
        {
            vsg::DescriptorSetLayoutBindings bindings;
            for (uint32_t i = 0; i < 4; ++i)
                bindings.push_back(
                    { i, i < 2 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
                        VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr });
            bindings[2].descriptorCount = layersPerPass;
            mLayout = vsg::PipelineLayout::create(
                vsg::DescriptorSetLayouts{ environmentLayout(), vsg::DescriptorSetLayout::create(bindings) },
                vsg::PushConstantRanges{ { VK_SHADER_STAGE_VERTEX_BIT, 0, 128 } });
            mBase = pipeline(mLayout, terrain_vert, terrain_frag, true, false);
            mAdd = pipeline(mLayout, terrain_vert, terrain_frag, true, true);
            bindings[2].descriptorCount = 1;
            for (uint32_t i = 4; i < 8; ++i)
                bindings.push_back(
                    { i, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr });
            mSkyLayout = vsg::PipelineLayout::create(
                vsg::DescriptorSetLayouts{ environmentLayout(), vsg::DescriptorSetLayout::create(bindings) },
                vsg::PushConstantRanges{ { VK_SHADER_STAGE_VERTEX_BIT, 0, 128 } });
            mSurface = pipeline(mSkyLayout, atmosphere_vert, atmosphere_frag, false, false);
            mSkyData->properties.dataVariance = mWaterData->properties.dataVariance = vsg::DYNAMIC_DATA;
            mRoot->addChild(mClouds);
            mRoot->addChild(mLand);
            mRoot->addChild(mObjects);
        }

        vsg::ref_ptr<vsg::StateGroup> pass(
            Pipeline program, vsg::ref_ptr<vsg::vec4Array> params, const vsg::ImageInfoList& maps, Image mask)
        {
            vsg::Descriptors bindings{ mLights, vsg::DescriptorBuffer::create(params, 1),
                vsg::DescriptorImage::create(maps, 2), vsg::DescriptorImage::create(mask, 3) };
            const bool sky = program == mSurface;
            if (sky)
            {
                for (uint32_t i = 0; i < 2; ++i)
                {
                    Image phase = mWhite, circle = mWhite;
                    if (!mPhases[i].empty())
                    {
                        phase = mTextures.load(std::string(i ? "textures/tx_secunda_" : "textures/tx_masser_")
                            + std::string(mPhases[i]) + ".dds");
                        circle = mTextures.load(
                            i ? "textures/tx_mooncircle_full_s.dds" : "textures/tx_mooncircle_full_m.dds");
                    }
                    bindings.push_back(vsg::DescriptorImage::create(phase, 4 + i * 2));
                    bindings.push_back(vsg::DescriptorImage::create(circle, 5 + i * 2));
                }
            }
            auto state = vsg::StateGroup::create();
            state->add(program);
            state->add(vsg::BindDescriptorSet::create(
                VK_PIPELINE_BIND_POINT_GRAPHICS, (sky ? mSkyLayout : mLayout).get(), 1, bindings));
            return state;
        }

        Tile tile(const Terrain::LandTile& mesh, size_t& layers, size_t& draws)
        {
            const auto count = mesh.mCount;
            auto indices = vsg::uintArray::create(static_cast<unsigned>(mesh.mIndices.size()));
            std::copy(mesh.mIndices.begin(), mesh.mIndices.end(), indices->begin());
            auto draw = vsg::VertexIndexDraw::create();
            Tile result;
            result.mMesh.mWide = indices;
            result.mMesh.mPositions = vertices<vsg::vec3Array>(mesh.mPositions, count);
            draw->assignArrays(vsg::DataList{ result.mMesh.mPositions, vertices<vsg::vec3Array>(mesh.mNormals, count),
                vertices<vsg::ubvec4Array>(mesh.mColors, count), vertices<vsg::vec2Array>(mesh.mUV, count) });
            draw->assignIndices(indices);
            draw->indexCount = static_cast<uint32_t>(indices->size());
            draw->instanceCount = 1;
            auto model = vsg::MatrixTransform::create(vsg::translate(mesh.mOrigin.x, mesh.mOrigin.y, mesh.mOrigin.z));
            // Only one draw is needed for depth. The color pass clips each region in the shader.
            auto passes = vsg::Switch::create();
            model->addChild(passes);
            std::span<const Terrain::LandLayer> remaining(mesh.mLayers);
            while (!remaining.empty())
            {
                const auto& layer = remaining.front();
                size_t size = 1;
                while (size < layersPerPass && size < remaining.size() && !remaining[size].mBase
                    && remaining[size].mBlend.mWidth == layer.mBlend.mWidth
                    && remaining[size].mBlend.mHeight == layer.mBlend.mHeight && !layer.mBlend.mPixels.empty())
                    ++size;
                const auto group = remaining.first(size);
                remaining = remaining.subspan(size);
                vsg::ImageInfoList maps;
                for (const auto& item : group)
                    maps.push_back(mTextures.load(item.mDiffuse));
                if (passes->children.empty())
                    result.mMesh.mAlbedo = VsgBounce::averageColour(*maps.front(), .45f);
                maps.resize(layersPerPass, maps.front());
                auto params = vsg::vec4Array::create(3u);
                (*params)[2] = vsg::vec4{ mesh.mGrid.x, mesh.mGrid.y, mesh.mGrid.z,
                    float(mBorders) + 2.f * float(mDebugChunks) };
                (*params)[0] = vsg::vec4{ float(layer.mX), float(layer.mY), float(mesh.mRegions), mesh.mRepeat };
                const float nudge = mesh.mCentered ? 0.f : .25f / mesh.mRepeat;
                (*params)[1] = vsg::vec4{ nudge, -nudge, mesh.mCentered ? 1.f : mesh.mRepeat / (mesh.mRepeat + 1.f),
                    layer.mBase ? float(size) : -float(size) };
                auto state = pass(
                    layer.mBase ? mBase : mAdd, params, maps, layer.mBlend.mPixels.empty() ? mWhite : blendMap(group));
                state->addChild(draw);
                passes->addChild(
                    passes->children.empty() ? vsg::MASK_ALL : colorViews | sceneMask(ScenePass::Map), state);
            }
            layers += mesh.mLayers.size();
            draws += passes->children.size();
            const auto& center = mesh.mCenter;
            result.mTransform = model->matrix;
            const vsg::dvec3 origin(mesh.mOrigin.x, mesh.mOrigin.y, mesh.mOrigin.z);
            const vsg::dvec3 world(center.x, center.y, center.z);
            result.mMesh.mSphere = vsg::dsphere(world - origin, mesh.mRadius);
            result.mNode = vsg::CullNode::create(vsg::dsphere(world, mesh.mRadius), model);
            return result;
        }

        void setFrame(unsigned mask, const ExteriorFrame& frame)
        {
            const bool borders = frame.mTerrain && frame.mTerrain->getBordersVisible();
            const bool chunks = frame.mTerrain && frame.mTerrain->debugChunks();
            if (mBorders != borders || mDebugChunks != chunks)
            {
                mBorders = borders;
                mDebugChunks = chunks;
                mTiles.clear();
                mDirty = true;
            }
            if (mWorld != frame.mTerrain)
            {
                mWorld = frame.mTerrain;
                mMistGrid[0].w = 0;
                mImmediate = true;
                mStaged.clear();
                mView.reset();
                mTiles.clear();
                mDirty = true;
            }
            if (mMask != mask)
            {
                mMask = mask;
                mImmediate = true;
                mDirty = true;
            }
            const bool sky = (mask & Mask_Sky) && (frame.mSkyEnabled || frame.mUnderwater);
            const bool clouds = sky && !frame.mUnderwater && !frame.mCloudMap.empty();
            const bool water = frame.mVisibleWater && (mask & (Mask_Water | Mask_SimpleWater));
            const std::string_view current = clouds ? frame.mCloudMap : std::string_view{};
            const std::string_view next = clouds ? frame.mNextCloudMap : std::string_view{};
            const bool animated = water && frame.mSurface;
            const std::array phases{ frame.mMoons[0].mPhase, frame.mMoons[1].mPhase };
            const bool surfaceChanged = water != mDrawWater || animated != mAnimated;
            if (phases != mPhases || current != mCurrent || next != mNext || sky != mDrawSky
                || frame.mUnderwater != mUnderwater || surfaceChanged)
            {
                mPhases = phases;
                mCurrent = current;
                mNext = next;
                mDrawWater = water;
                mDrawSky = sky;
                mUnderwater = frame.mUnderwater;
                mClouds->children.clear();
                if (surfaceChanged)
                {
                    mSurfaceMap = {};
                    mLastFrame = nullptr;
                    mAnimatedMap = {};
                    mAnimated = animated;
                }
                if (sky)
                {
                    auto base = clouds ? mTextures.load(mCurrent) : mTextures.texture(nullptr, false);
                    auto state = pass(mSurface, mSkyData, { base }, mNext.empty() ? base : mTextures.load(mNext));
                    state->addChild(SkyMesh().draw(frame, clouds));
                    mClouds->addChild(state);
                }
                mSkyDirty = true;
                Log(Debug::Verbose) << "VSG atmosphere: clouds=" << current << " next=" << next << " water=" << water
                                    << " moons=" << mPhases[0] << "," << mPhases[1] << " underwater=" << mUnderwater;
            }
            mPendingFrame = animated ? frame.mSurface : nullptr;
            const auto& sun = frame.mSunDirection;
            (*mSkyData)[5] = vsg::vec4(sun[0], sun[1], sun[2], frame.mSunSpecular[3]);
            size_t index = 7;
            // One diffuse lobe for the visible discs. Opposing directions cancel
            // and an unlit phase contributes nothing, even at full opacity.
            vsg::vec3 axis{};
            for (const auto& moon : frame.mMoons)
            {
                for (const auto& value : { moon.mDirection, moon.mRight, moon.mTint })
                    (*mSkyData)[index++] = vsg::vec4(value[0], value[1], value[2], value[3]);
                const auto& dir = moon.mDirection;
                const float weight = moon.mIlluminatedFraction * moon.mTint[3] * moon.mRight[3]
                    * std::clamp(dir[2] * 3.f, 0.f, 1.f);
                axis += vsg::vec3(dir[0], dir[1], dir[2]) * weight;
            }
            const float power = vsg::length(axis);
            mMoonlight = power > 0 ? vsg::vec4(axis / power, std::min(power, 1.f)) : vsg::vec4{};
            const auto& disc = frame.mSunDisc;
            (*mSkyData)[6] = vsg::vec4(disc[0], disc[1], disc[2], disc[3]);
            const auto& spec = frame.mSunSpecular;
            (*mWaterData)[38] = vsg::vec4(spec[0], spec[1], spec[2], spec[3]);
            const size_t count = std::min<size_t>(32, frame.mRipples.size());
            (*mWaterData)[5]
                = vsg::vec4(static_cast<float>(count), frame.mSurfaceAlpha, frame.mSurfaceScale, float(animated));
            for (size_t i = 0; i < count; ++i)
            {
                const auto& ripple = frame.mRipples[i];
                (*mWaterData)[6 + i] = vsg::vec4(ripple[0], ripple[1], ripple[2], 0);
            }
            for (auto data : { mSkyData, mWaterData })
            {
                (*data)[0] = vsg::vec4{ frame.mSky[0], frame.mSky[1], frame.mSky[2], float(clouds) };
                (*data)[1] = vsg::vec4{ frame.mCloudTint[0], frame.mCloudTint[1], frame.mCloudTint[2], 1 };
                (*data)[2] = vsg::vec4{ frame.mCloudOffset, frame.mCloudBlend, frame.mWind, frame.mRain };
                (*data)[3] = vsg::vec4{ frame.mWaterHeight, static_cast<float>(frame.mTime), float(frame.mUnderwater),
                    float(data == mWaterData) };
                const auto& rotation = frame.mCloudRotation;
                (*data)[4] = vsg::vec4(rotation[0], rotation[1], rotation[2], rotation[3]);
                data->dirty();
            }
        }

        // The local profile can switch water materials while gameplay is
        // paused. Upload animated frames only when that material is active.
        void selectWater(bool shaderWater)
        {
            if (!mDrawWater)
                return;
            const bool animated = mAnimated && !shaderWater;
            if (!animated && !mWaveMap)
            {
                mWaveMap = mTextures.load("textures/numidium/water_nm.png");
                mWaveMap->sampler->maxLod = VK_LOD_CLAMP_NONE;
            }
            if (animated && mLastFrame != mPendingFrame)
            {
                auto pixels = copyVsgPixels(*mPendingFrame);
                auto previous = mAnimatedMap ? mAnimatedMap->imageView->image->data : vsg::ref_ptr<vsg::Data>{};
                if (previous && previous->properties.format == pixels->properties.format
                    && previous->width() == pixels->width() && previous->height() == pixels->height()
                    && previous->dataSize() == pixels->dataSize())
                {
                    std::memcpy(previous->dataPointer(), pixels->dataPointer(), pixels->dataSize());
                    previous->dirty();
                }
                else
                {
                    pixels->properties.dataVariance = vsg::DYNAMIC_DATA;
                    auto sampler = vsg::Sampler::create();
                    sampler->maxLod = static_cast<float>(pixels->properties.mipLevels);
                    mAnimatedMap = vsg::ImageInfo::create(sampler, pixels);
                    mSkyDirty = true;
                    Log(Debug::Verbose) << "VSG animated surface: " << mPendingFrame->mWidth << "x"
                                        << mPendingFrame->mHeight;
                }
                mLastFrame = mPendingFrame;
            }
            mSurfaceMap = animated ? mAnimatedMap : mWaveMap;
            (*mWaterData)[5].w = float(animated);
            mWaterData->dirty();
        }

        void publish()
        {
            mObjects->children = { mFront->root() };
            mCasters->children = { mFront->objects() };
            mStaticCasters->children = { mFront->staticCasters() };
            if (mPaging)
                mCompute->children = { mFront->compute() };
        }

        // Keep the previous stitched mesh intact until all of its replacements
        // are ready. Read the live terrain storage only on the scene thread.
        bool stageTerrain()
        {
            using Clock = std::chrono::steady_clock;
            if (mTextureLoad.valid())
            {
                if (!mImmediate && mTextureLoad.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
                    return false;
                mTextureLoad.get();
            }
            if (mImmediate)
                return true;

            const auto deadline = Clock::now() + std::chrono::milliseconds(1);
            const auto pages = mView.tiles();
            std::set<std::string> missing;
            bool complete = true;
            for (size_t i = 0; i < pages.size(); ++i)
            {
                const auto key = pages[i];
                if (!key || mTiles.contains(key) || mStaged.contains(key))
                    continue;
                auto& mesh = mStaged.emplace(key, mView.tile(*mWorld, i)).first->second;
                for (const auto& layer : mesh.mLayers)
                    if (!mTextures.contains(layer.mDiffuse))
                        missing.insert(layer.mDiffuse);
                if (Clock::now() >= deadline)
                {
                    complete = false;
                    break;
                }
            }
            if (missing.empty())
                return complete;

            mTextureLoad = std::async(std::launch::async, [cache = &mTextures, names = std::move(missing)] {
                Misc::StreamingProfile profile("worker.terrainTextures");
                for (const auto& name : names)
                    cache->load(name);
            });
            return false;
        }

        Changes update(unsigned frame)
        {
            Changes changes;
            changes.mSky = std::exchange(mSkyDirty, false);
            if (mPending.valid()
                && (mImmediate || mPending.wait_for(std::chrono::seconds(0)) == std::future_status::ready))
            {
                mPending.get();
                if (!mImmediate)
                {
                    std::swap(mFront, mBack);
                    publish();
                    changes.mScenery = true;
                }
            }
            // Coalesce movement until the previous branch has been published.
            // The frame slot for that branch is still in flight on the swap frame.
            if ((!mDirty && !mRefresh) || mPending.valid() || changes.mScenery)
                return changes;
            if (mTiles.empty())
                mImmediate = true;
            if (!stageTerrain())
                return changes;
            mDirty = false;
            changes.mTerrain = true;
            decltype(mTiles) next;
            mLand->children.clear();
            size_t reused = 0, layers = 0, draws = 0;
            const auto pages = mView.tiles();
            for (size_t index = 0; index < pages.size(); ++index)
            {
                const auto key = pages[index];
                if (!key)
                    continue;
                auto& node = next[key];
                if (auto i = mTiles.find(key); i != mTiles.end())
                {
                    node = i->second;
                    ++reused;
                }
                else if (mImmediate)
                    node = tile(mView.tile(*mWorld, index), layers, draws);
                else
                    node = tile(mStaged.at(key), layers, draws);
                if (mMask & Mask_Terrain)
                    mLand->addChild(node.mNode);
            }
            mTiles = std::move(next);
            mStaged.clear();
            if (mRefresh || mImmediate)
            {
                auto capture = mView.captureObjects(frame, mMask & (Mask_Static | Mask_Groundcover | Mask_Billboard));
                if (mImmediate || !mPaging || pages.empty())
                {
                    mFront->update(capture(), VsgActors::Mode::Pages);
                    publish();
                    changes.mScenery = true;
                }
                else
                {
                    mBack->sharePageResources(*mFront);
                    mPending = std::async(std::launch::async, [target = mBack.get(), data = std::move(capture)] {
                        Misc::StreamingProfile profile("worker.scenery");
                        target->update(data(), VsgActors::Mode::Pages);
                    });
                }
                mImmediate = false;
                mRefresh = false;
            }
            mTextures.prune();
            Log(Debug::Verbose) << "VSG terrain: " << mLand->children.size() << " chunks, " << reused << " reused, "
                                << pages.size() << " object pages, " << mTextures.size() << " textures, " << layers
                                << " new terrain layers in " << draws << " passes";
            return changes;
        }
    };

    VsgExterior::VsgExterior(
        const VFS::Manager& vfs, vsg::ref_ptr<vsg::vec4Array> lights, Resource::ImageManager* assets)
        : mImpl(std::make_unique<Impl>(vfs, lights, assets))
    {
    }

    VsgExterior::~VsgExterior() = default;

    void VsgExterior::setFrame(unsigned mask, const ExteriorFrame& frame)
    {
        mImpl->setFrame(mask, frame);
    }

    void VsgExterior::setLighting(const Render::LightingProfile& profile)
    {
        mImpl->selectWater(profile.mReflectionDetail >= 0);
        auto& sky = *mImpl->mSkyData;
        mImpl->mSunScattering = vsg::vec4{};
        mImpl->mSkyLight = vsg::vec4{};
        if (mImpl->mDrawSky && !mImpl->mUnderwater && profile.mExposure > 0)
        {
            // Follow the visible disc. The light used to cast shadows can have a different orbit.
            const vsg::vec3 axis = sky[5].xyz;
            const float length = vsg::length(axis);
            if (length > 0)
            {
                const auto dir = axis / length;
                const float visibility = std::clamp(sky[6].w, 0.f, 1.f) * std::clamp(dir.z * 12.f, 0.f, 1.f);
                mImpl->mSunScattering = vsg::vec4(dir, profile.mSunScattering * visibility);
            }
            mImpl->mSkyLight = vsg::vec4(vsg::vec3(sky[0].xyz), profile.mSkyLight);
        }
        sky[1].w = mImpl->mSunScattering.w;
        sky[2].w = float(profile.mCloudQuality > 0 && profile.mExposure > 0 && !mImpl->mUnderwater);
        sky[13] = vsg::vec4(mImpl->mUnderwater ? 0.f : profile.mAerialPerspective, profile.mSunGlare,
            profile.mAirScattering, profile.mCloudLighting);
        sky[14] = mImpl->mUnderwater ? vsg::vec4{}
                                    : vsg::vec4(profile.mTwilight, profile.mTwilightWarmth, profile.mNightDarkness,
                                          profile.mCloudRim);
        sky.dirty();
    }

    vsg::vec4 VsgExterior::moonlight() const
    {
        return mImpl->mMoonlight;
    }

    float VsgExterior::sunVisibility() const
    {
        return std::clamp((*mImpl->mSkyData)[6].w, 0.f, 1.f) * std::clamp(mImpl->mSunScattering.z * 12.f, 0.f, 1.f);
    }

    vsg::vec4 VsgExterior::sunScattering() const
    {
        return mImpl->mSunScattering;
    }

    vsg::vec4 VsgExterior::skyLight() const
    {
        return mImpl->mSkyLight;
    }

    const VsgExterior::MistGrid& VsgExterior::mistGrid(const vsg::dvec3& eye) const
    {
        // Anchor samples to the terrain lattice. Walking across a grid boundary
        // only requires querying the newly visible row or column of heights.
        constexpr float spacing = 384.f;
        const float left = static_cast<float>(std::floor(eye.x / spacing) - mistWidth / 2) * spacing;
        const float bottom = static_cast<float>(std::floor(eye.y / spacing) - mistWidth / 2) * spacing;
        auto& grid = mImpl->mMistGrid;
        const bool valid = grid[0].w != 0;
        if (valid && grid[0].x == left && grid[0].y == bottom)
            return grid;

        const auto previous = grid;
        const int dx = static_cast<int>((left - previous[0].x) / spacing);
        const int dy = static_cast<int>((bottom - previous[0].y) / spacing);
        grid[0] = vsg::vec4(left, bottom, 1.f / spacing, mistWidth);
        for (int y = 0; y < mistWidth; ++y)
        {
            for (int x = 0; x < mistWidth; ++x)
            {
                float& height = grid[1 + (y * mistWidth + x) / 4][x % 4];
                if (valid && x + dx >= 0 && x + dx < mistWidth && y + dy >= 0 && y + dy < mistWidth)
                    height = previous[1 + ((y + dy) * mistWidth + x + dx) / 4][(x + dx) % 4];
                else
                    height = mImpl->mWorld->getHeightAt({ left + spacing * x, bottom + spacing * y, 0.f });
            }
        }
        return grid;
    }

    void VsgExterior::gather(VsgBounce& field) const
    {
        if (mImpl->mMask & Mask_Terrain)
            for (const auto& [id, tile] : mImpl->mTiles)
                field.geometry(tile.mNode.get(), tile.mMesh, tile.mTransform);
        if (mImpl->mFront)
            mImpl->mFront->gather(field);
    }

    bool VsgExterior::hasTerrain() const
    {
        return mImpl->mWorld != nullptr;
    }

    vsg::ref_ptr<vsg::Group> VsgExterior::enablePaging(
        vsg::ref_ptr<vsg::Camera> camera, PFN_vkCmdDrawIndexedIndirectCountKHR drawCount)
    {
        mImpl->mFront->enablePaging(camera, drawCount);
        mImpl->mBack->enablePaging(camera, drawCount);
        mImpl->mPaging = true;
        return mImpl->mCompute;
    }

    void VsgExterior::prepare(const AuxiliaryViews& views, unsigned slot)
    {
        if (views.mStats)
        {
            views.mStats->mTerrain = static_cast<unsigned>(mImpl->mTiles.size());
            views.mStats->mTextures = static_cast<unsigned>(mImpl->mTextures.size());
        }
        mImpl->mFront->prepare(views, slot);
    }

    void VsgExterior::selectPages(const vsg::dvec3& eye, double referenceTime)
    {
        if (!mImpl->mWorld)
            return;
        if (mImpl->mView.select(*mImpl->mWorld, { eye.x, eye.y, eye.z }, referenceTime))
        {
            mImpl->mStaged.clear();
            mImpl->mRefresh = true;
            mImpl->mDirty = true;
        }
        // Large discontinuities (teleports and restores) must not present the previous region.
        if (mImpl->mRefresh || mImpl->mPending.valid())
        {
            auto& world = *mImpl->mWorld;
            const float cellSize = world.getStorage()->getCellWorldSize(world.getWorldspace());
            if (vsg::length(eye - mImpl->mEye) > cellSize / 8)
                mImpl->mImmediate = mImpl->mDirty = true;
        }
        mImpl->mEye = eye;
    }

    VsgExterior::Changes VsgExterior::update(unsigned frame)
    {
        Misc::StreamingProfile profile("renderer.exterior");
        return mImpl->update(frame);
    }

    vsg::ref_ptr<vsg::Group> VsgExterior::sky() const
    {
        return mImpl->mClouds;
    }

    vsg::ref_ptr<vsg::Group> VsgExterior::terrain() const
    {
        return mImpl->mLand;
    }
    vsg::ref_ptr<vsg::Group> VsgExterior::staticCasters() const
    {
        return mImpl->mStaticCasters;
    }

    vsg::ref_ptr<vsg::Group> VsgExterior::casters() const
    {
        return mImpl->mCasters;
    }

    vsg::ref_ptr<vsg::Group> VsgExterior::objects() const
    {
        return mImpl->mObjects;
    }
    vsg::ref_ptr<vsg::ImageInfo> VsgExterior::surfaceMap() const
    {
        return mImpl->mSurfaceMap;
    }
    vsg::ref_ptr<vsg::vec4Array> VsgExterior::water() const
    {
        return mImpl->mWaterData;
    }

    vsg::ref_ptr<vsg::Group> VsgExterior::root() const
    {
        return mImpl->mRoot;
    }
}
