#include "vsgexterior.hpp"
#include "vsgviews.hpp"

#include "vismask.hpp"
#include "vsgactors.hpp"
#include "vsgtextures.hpp"

#include <components/debug/debuglog.hpp>
#include <components/esm/util.hpp>
#include <components/terrain/quadtreeworld.hpp>
#include <components/terrain/storage.hpp>
#include <components/terrain/terraindrawable.hpp>

#include <osg/Geometry>
#include <osg/Image>
#include <osg/Transform>
#include <vsg/all.h>

#include <algorithm>
#include <cstring>
#include <map>

#include "atmosphere.frag.hpp"
#include "atmosphere.vert.hpp"
#include "terrain.frag.hpp"
#include "terrain.vert.hpp"

namespace MWRender
{
    namespace
    {
        using Page = Terrain::PageView::Page;
        using Image = vsg::ref_ptr<vsg::ImageInfo>;
        using Pipeline = vsg::ref_ptr<vsg::BindGraphicsPipeline>;

        template <class Array>
        vsg::ref_ptr<Array> vertices(const osg::Array* source, unsigned count)
        {
            auto result = Array::create(count);
            if (!source || source->getTotalDataSize() != result->dataSize())
                throw std::runtime_error("Invalid terrain attribute stream");
            std::memcpy(result->dataPointer(), source->getDataPointer(), result->dataSize());
            return result;
        }

        // The source sky already carries its horizon alpha and texture coordinates.
        // Flatten the small meshes once. Weather and sun changes only update uniforms.
        struct SkyMesh final : osg::NodeVisitor
        {
            std::vector<vsg::vec4> mPositions, mAttributes;
            float mLayer = 0;

            SkyMesh()
                : osg::NodeVisitor(TRAVERSE_ALL_CHILDREN)
            {
                // Background covers any gaps in the skydome and the underwater view.
                mPositions = { { -1, -1, 0, 0 }, { 3, -1, 0, 0 }, { -1, 3, 0, 0 } };
                mAttributes.resize(3);
            }

            void apply(osg::Geometry& geometry) override
            {
                auto* vertices = dynamic_cast<osg::Vec3Array*>(geometry.getVertexArray());
                auto* colors = dynamic_cast<osg::Vec4Array*>(geometry.getColorArray());
                auto* uv = dynamic_cast<osg::Vec2Array*>(geometry.getTexCoordArray(0));
                if (!vertices)
                    return;
                const auto transform = osg::computeLocalToWorld(getNodePath());
                const auto indices = triangleIndices(geometry, vertices->getNumElements());
                for (const auto index : *indices)
                {
                    const auto p = (*vertices)[index] * transform;
                    const auto st = uv && index < uv->size() ? (*uv)[index] : osg::Vec2f();
                    const auto alpha = colors && index < colors->size() ? (*colors)[index].a() : 1.f;
                    mPositions.emplace_back(float(p.x()), float(p.y()), float(p.z()), mLayer);
                    mAttributes.emplace_back(st.x(), st.y(), alpha, 0.f);
                }
            }

            vsg::ref_ptr<vsg::VertexDraw> draw(const ExteriorFrame& frame, bool clouds)
            {
                if (frame.mAtmosphere && !frame.mUnderwater)
                {
                    mLayer = 1;
                    frame.mAtmosphere->accept(*this);
                }
                if (frame.mClouds && clouds)
                {
                    mLayer = 2;
                    frame.mClouds->accept(*this);
                    if (!frame.mNextCloudMap.empty())
                    {
                        mLayer = 3;
                        frame.mClouds->accept(*this);
                    }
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

        Image blendMap(const osg::Image* source)
        {
            auto pixels = vsg::ubyteArray2D::create(source ? source->s() : 1, source ? source->t() : 1);
            pixels->properties.format = VK_FORMAT_R8_UNORM;
            if (source)
            {
                if (source->getPixelSizeInBits() != 8 || !source->data())
                    throw std::runtime_error("Invalid terrain blend map");
                for (int y = 0; y < source->t(); ++y)
                    std::memcpy(pixels->dataPointer(size_t(y) * source->s()), source->data(0, y), source->s());
            }
            else
                *pixels->begin() = 255;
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
                attachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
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
        VsgActors mObjects;
        Terrain::QuadTreeWorld* mWorld = nullptr;
        Terrain::PageView mView;
        // Grid changes rebuild parent transforms even when the stitched terrain mesh is unchanged.
        std::map<osg::ref_ptr<osg::Node>, vsg::ref_ptr<vsg::Node>> mTiles;
        std::vector<osg::ref_ptr<osg::Group>> mPageRoots;
        unsigned mMask = 0;
        bool mDirty = true;
        vsg::ref_ptr<vsg::Group> mRoot = vsg::Group::create();
        vsg::ref_ptr<vsg::Group> mLand = vsg::Group::create();
        vsg::ref_ptr<vsg::Group> mClouds = vsg::Group::create();
        Image mSurfaceMap;
        osg::ref_ptr<const osg::Image> mLastFrame;
        bool mAnimated = false;
        vsg::ref_ptr<vsg::DescriptorBuffer> mLights;
        vsg::ref_ptr<vsg::PipelineLayout> mLayout;
        Pipeline mBase, mAdd, mSurface;
        Image mWhite = blendMap(nullptr);
        std::string mCurrent, mNext;
        bool mDrawWater = false, mDrawSky = false, mUnderwater = false;
        vsg::ref_ptr<vsg::vec4Array> mSkyData = vsg::vec4Array::create(7u);
        vsg::ref_ptr<vsg::vec4Array> mWaterData = vsg::vec4Array::create(39u);

        Impl(const VFS::Manager& vfs, vsg::ref_ptr<vsg::vec4Array> lights)
            : mTextures(vfs)
            , mObjects(lights)
            , mLights(vsg::DescriptorBuffer::create(lights, 0))
        {
            vsg::DescriptorSetLayoutBindings bindings;
            for (uint32_t i = 0; i < 4; ++i)
                bindings.push_back(
                    { i, i < 2 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
                        VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr });
            mLayout = vsg::PipelineLayout::create(
                vsg::DescriptorSetLayouts{ environmentLayout(), vsg::DescriptorSetLayout::create(bindings) },
                vsg::PushConstantRanges{ { VK_SHADER_STAGE_VERTEX_BIT, 0, 128 } });
            mBase = pipeline(mLayout, terrain_vert, terrain_frag, true, false);
            mAdd = pipeline(mLayout, terrain_vert, terrain_frag, true, true);
            mSurface = pipeline(mLayout, atmosphere_vert, atmosphere_frag, false, false);
            mSkyData->properties.dataVariance = mWaterData->properties.dataVariance = vsg::DYNAMIC_DATA;
            mRoot->addChild(mClouds);
            mRoot->addChild(mLand);
            mRoot->addChild(mObjects.root());
        }

        vsg::ref_ptr<vsg::StateGroup> pass(Pipeline program, vsg::ref_ptr<vsg::vec4Array> params, Image map, Image mask)
        {
            vsg::Descriptors bindings{ mLights, vsg::DescriptorBuffer::create(params, 1),
                vsg::DescriptorImage::create(map, 2), vsg::DescriptorImage::create(mask, 3) };
            auto state = vsg::StateGroup::create();
            state->add(program);
            state->add(vsg::BindDescriptorSet::create(VK_PIPELINE_BIND_POINT_GRAPHICS, mLayout.get(), 1, bindings));
            return state;
        }

        vsg::ref_ptr<vsg::Node> tile(const Page& page)
        {
            const auto& mesh = static_cast<const Terrain::TerrainDrawable&>(*page.mRoot->getChild(0));
            const auto count = mesh.getVertexArray()->getNumElements();
            const auto* elements = mesh.getPrimitiveSet(0);
            auto indices = vsg::uintArray::create(elements->getNumIndices());
            for (unsigned i = 0; i < indices->size(); ++i)
                (*indices)[i] = elements->index(i);
            auto draw = vsg::VertexIndexDraw::create();
            draw->assignArrays(vsg::DataList{ vertices<vsg::vec3Array>(mesh.getVertexArray(), count),
                vertices<vsg::vec3Array>(mesh.getNormalArray(), count),
                vertices<vsg::ubvec4Array>(mesh.getColorArray(), count),
                vertices<vsg::vec2Array>(mesh.getTexCoordArray(0), count) });
            draw->assignIndices(indices);
            draw->indexCount = static_cast<uint32_t>(indices->size());
            draw->instanceCount = 1;

            auto& storage = *mWorld->getStorage();
            const auto space = mWorld->getWorldspace();
            const double scale = storage.getCellWorldSize(space);
            auto model
                = vsg::MatrixTransform::create(vsg::translate(page.mCenter.x() * scale, page.mCenter.y() * scale, 0.0));
            // Sample the source layers even at composite LODs. Split material work at cell boundaries so
            // blend map resolution and layer counts are bounded independently of the mesh LOD.
            // All materials reference the same stitched mesh. Only the first
            // draw is needed for depth, without the color shader's region clip.
            auto passes = vsg::Switch::create();
            model->addChild(passes);
            const int regions = std::max(1, static_cast<int>(page.mSize));
            const float size = page.mSize / regions;
            const float repeat = static_cast<float>(storage.getTextureTileCount(size, space));
            for (int y = 0; y < regions; ++y)
                for (int x = 0; x < regions; ++x)
                {
                    const auto center
                        = page.mCenter + osg::Vec2f(x + .5f - .5f * regions, y + .5f - .5f * regions) * size;
                    Terrain::Storage::ImageVector masks;
                    std::vector<Terrain::LayerInfo> layers;
                    storage.getBlendmaps(size, center, masks, layers, space);
                    for (size_t i = 0; i < layers.size(); ++i)
                    {
                        auto params = vsg::vec4Array::create(2u);
                        (*params)[0] = vsg::vec4{ float(x), float(y), float(regions), repeat };
                        const bool centered = ESM::isEsm4Ext(space);
                        const float nudge = centered ? 0.f : .25f / repeat;
                        (*params)[1]
                            = vsg::vec4{ nudge, -nudge, centered ? 1.f : repeat / (repeat + 1.f), float(i != 0) };
                        auto map = mTextures.load(std::string(layers[i].mDiffuseMap.value()));
                        auto state
                            = pass(i == 0 ? mBase : mAdd, params, map, masks.empty() ? mWhite : blendMap(masks.at(i)));
                        state->addChild(draw);
                        passes->addChild(
                            passes->children.empty() ? vsg::MASK_ALL : colorViews | sceneMask(ScenePass::Map), state);
                    }
                }
            const auto& bound = mesh.getBound();
            const auto& center = bound.center();
            return vsg::CullNode::create(
                vsg::dsphere(center.x() + page.mCenter.x() * scale, center.y() + page.mCenter.y() * scale,
                    double(center.z()), double(bound.radius())),
                model);
        }

        void setFrame(osg::Camera& camera, const ExteriorFrame& frame)
        {
            if (mWorld != frame.mTerrain)
            {
                mWorld = frame.mTerrain;
                mView = {};
                mTiles.clear();
                mDirty = true;
            }
            const unsigned mask = camera.getCullMask();
            if (mMask != mask)
            {
                mMask = mask;
                mDirty = true;
            }
            const bool sky = (mask & Mask_Sky) && (frame.mSkyEnabled || frame.mUnderwater);
            const bool clouds = sky && !frame.mUnderwater && !frame.mCloudMap.empty();
            const bool water = frame.mVisibleWater && (mask & (Mask_Water | Mask_SimpleWater));
            const std::string_view current = clouds ? frame.mCloudMap : std::string_view{};
            const std::string_view next = clouds ? frame.mNextCloudMap : std::string_view{};
            const bool animated = water && frame.mSurface;
            if (current != mCurrent || next != mNext || water != mDrawWater || sky != mDrawSky
                || frame.mUnderwater != mUnderwater || animated != mAnimated)
            {
                mCurrent = current;
                mNext = next;
                mDrawWater = water;
                mDrawSky = sky;
                mUnderwater = frame.mUnderwater;
                mClouds->children.clear();
                mSurfaceMap = {};
                mLastFrame = nullptr;
                mAnimated = animated;
                if (sky)
                {
                    auto base = clouds ? mTextures.load(mCurrent) : mTextures.texture(nullptr, false);
                    auto state = pass(mSurface, mSkyData, base, mNext.empty() ? base : mTextures.load(mNext));
                    state->addChild(SkyMesh().draw(frame, clouds));
                    mClouds->addChild(state);
                }
                if (water && !animated)
                {
                    mSurfaceMap = mTextures.load("textures/numidium/water_nm.png");
                    mSurfaceMap->sampler->maxLod = VK_LOD_CLAMP_NONE;
                }
                mDirty = true;
                Log(Debug::Verbose) << "VSG atmosphere: clouds=" << current << " next=" << next << " water=" << water;
            }
            if (animated && mLastFrame != frame.mSurface)
            {
                auto pixels = copyVsgPixels(*frame.mSurface);
                auto previous = mSurfaceMap ? mSurfaceMap->imageView->image->data : vsg::ref_ptr<vsg::Data>{};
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
                    mSurfaceMap = vsg::ImageInfo::create(sampler, pixels);
                    mDirty = true;
                    Log(Debug::Verbose) << "VSG animated surface: " << frame.mSurface->s() << "x"
                                        << frame.mSurface->t();
                }
                mLastFrame = frame.mSurface;
            }
            const auto& sun = frame.mSunDirection;
            (*mSkyData)[5] = vsg::vec4(sun[0], sun[1], sun[2], frame.mSunSpecular[3]);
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

        bool update(unsigned frame)
        {
            const auto& pages = mView.mPages;
            if (!mDirty && std::ranges::equal(pages, mPageRoots, {}, &Page::mRoot))
                return false;
            mDirty = false;
            decltype(mTiles) next;
            mPageRoots.clear();
            std::vector<osg::Group*> roots;
            mLand->children.clear();
            size_t reused = 0;
            for (const auto& page : pages)
            {
                mPageRoots.push_back(page.mRoot);
                if (!page.mRoot->getNumChildren())
                    continue;
                auto* mesh = page.mRoot->getChild(0);
                auto& node = next[mesh];
                if (auto i = mTiles.find(mesh); i != mTiles.end())
                {
                    node = i->second;
                    ++reused;
                }
                else if (dynamic_cast<Terrain::TerrainDrawable*>(mesh))
                    node = tile(page);
                if (node && (mMask & Mask_Terrain))
                    mLand->addChild(node);
                if (page.mRoot->getNumChildren() > 1)
                    roots.push_back(page.mRoot);
            }
            mTiles = std::move(next);
            mObjects.setPages(roots, mMask);
            mObjects.update(frame);
            mTextures.prune();
            Log(Debug::Verbose) << "VSG terrain: " << mLand->children.size() << " chunks, " << reused << " reused, "
                                << roots.size() << " object pages, " << mTextures.size() << " textures";
            return true;
        }
    };

    VsgExterior::VsgExterior(const VFS::Manager& vfs, vsg::ref_ptr<vsg::vec4Array> lights)
        : mImpl(std::make_unique<Impl>(vfs, lights))
    {
    }

    VsgExterior::~VsgExterior() = default;

    void VsgExterior::setFrame(osg::Camera& camera, const ExteriorFrame& frame)
    {
        mImpl->setFrame(camera, frame);
    }

    bool VsgExterior::hasTerrain() const
    {
        return mImpl->mWorld != nullptr;
    }

    void VsgExterior::selectPages(const vsg::dvec3& eye, double referenceTime)
    {
        if (mImpl->mWorld)
            mImpl->mWorld->selectPages(mImpl->mView,
                osg::Vec3f(static_cast<float>(eye.x), static_cast<float>(eye.y), static_cast<float>(eye.z)),
                referenceTime);
    }

    bool VsgExterior::update(unsigned frame)
    {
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
    vsg::ref_ptr<vsg::Group> VsgExterior::casters() const
    {
        return mImpl->mObjects.objects();
    }

    vsg::ref_ptr<vsg::Group> VsgExterior::objects() const
    {
        return mImpl->mObjects.root();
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
