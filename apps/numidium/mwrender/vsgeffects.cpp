#include "vsgeffects.hpp"

#include "shadow.frag.hpp"
#include "vsgactors.hpp"
#include "vsgexterior.hpp"
#include "vsgviews.hpp"

#include <components/debug/debuglog.hpp>
#include <components/settings/shadermanager.hpp>
#include <components/settings/values.hpp>

#include <vsg/all.h>

#include <algorithm>
#include <cmath>
#include <set>

#include "composite.frag.hpp"
#include "composite.vert.hpp"

namespace MWRender
{
    void addShadowStage(vsg::ShaderStages& stages)
    {
        stages.back()->mask = colorViews;
        auto shadow = vsg::ShaderStage::create(VK_SHADER_STAGE_FRAGMENT_BIT, "main",
            vsg::ShaderModule::SPIRV(std::begin(shadow_frag), std::end(shadow_frag)));
        shadow->mask = sceneMask(ScenePass::Shadow);
        stages.push_back(shadow);
    }

    namespace
    {
        using Image = vsg::ref_ptr<vsg::ImageInfo>;

        struct Projection final : vsg::Inherit<vsg::ProjectionMatrix, Projection>
        {
            vsg::dmat4 mMatrix;
            vsg::dmat4 transform() const override { return mMatrix; }
        };

        // Attachments stay on the graphics queue. Before the next pass writes
        // them, wait for the last frame's fragment reads to finish.
        struct Target
        {
            vsg::ref_ptr<vsg::RenderGraph> mGraph = vsg::RenderGraph::create();
            Image mColor, mDepth;

            Target(vsg::Window& window, unsigned w, unsigned h, bool depthOnly = false)
            {
                auto* device = window.getDevice().get();
                const auto format = window.surfaceFormat().format;
                const auto create = [&](bool depth) {
                    auto image = vsg::Image::create();
                    image->imageType = VK_IMAGE_TYPE_2D;
                    image->mipLevels = image->arrayLayers = 1;
                    image->format = depth ? VK_FORMAT_D32_SFLOAT : format;
                    image->extent = { w, h, 1 };
                    image->usage = VK_IMAGE_USAGE_SAMPLED_BIT
                        | (depth ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
                    auto view = vsg::createImageView(
                        device, image, depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT);
                    auto sampler = vsg::Sampler::create();
                    sampler->addressModeU = sampler->addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
                    sampler->maxLod = 0;
                    if (depth)
                    {
                        sampler->minFilter = sampler->magFilter = VK_FILTER_NEAREST;
                        sampler->mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
                    }
                    return vsg::ImageInfo::create(sampler, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
                };
                if (!depthOnly)
                    mColor = create(false);
                mDepth = create(true);
                auto color = vsg::defaultColorAttachment(format);
                auto depth = vsg::defaultDepthAttachment(VK_FORMAT_D32_SFLOAT);
                depth.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
                color.finalLayout = depth.finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                vsg::SubpassDescription pass{};
                vsg::RenderPass::Attachments attachments;
                vsg::ImageViews images;
                if (!depthOnly)
                {
                    attachments.push_back(color);
                    images.push_back(mColor->imageView);
                    pass.colorAttachments.push_back({ 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL });
                }
                attachments.push_back(depth);
                images.push_back(mDepth->imageView);
                pass.depthStencilAttachments.push_back(
                    { depthOnly ? 0u : 1u, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL });
                vsg::SubpassDependency reuse{}, ready{};
                reuse.srcSubpass = ready.dstSubpass = VK_SUBPASS_EXTERNAL;
                reuse.dstSubpass = ready.srcSubpass = 0;
                reuse.srcStageMask = ready.dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
                reuse.dstStageMask = ready.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT
                    | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
                reuse.srcAccessMask = ready.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
                reuse.dstAccessMask = ready.srcAccessMask
                    = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
                auto renderPass = vsg::RenderPass::create(device, attachments, vsg::RenderPass::Subpasses{ pass },
                    vsg::RenderPass::Dependencies{ reuse, ready });
                mGraph->framebuffer = vsg::Framebuffer::create(renderPass, images, w, h, 1);
                mGraph->renderArea = { { 0, 0 }, { w, h } };
                mGraph->windowResizeHandler = {};
                mGraph->clearValues.resize(images.size());
                mGraph->clearValues.back().depthStencil = { 0, 0 };
            }
        };

        vsg::ref_ptr<vsg::StateGroup> composite(const vsg::Descriptors& descriptors)
        {
            vsg::DescriptorSetLayoutBindings bindings;
            for (const auto& d : descriptors)
                bindings.push_back({ d->dstBinding, d->descriptorType, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr });
            auto layout
                = vsg::PipelineLayout::create(vsg::DescriptorSetLayouts{ vsg::DescriptorSetLayout::create(bindings) },
                    vsg::PushConstantRanges{ { VK_SHADER_STAGE_VERTEX_BIT, 0, 128 } });
            auto stages = vsg::ShaderStages{ vsg::ShaderStage::create(VK_SHADER_STAGE_VERTEX_BIT, "main",
                                                 vsg::ShaderModule::SPIRV(
                                                     std::begin(composite_vert), std::end(composite_vert))),
                vsg::ShaderStage::create(VK_SHADER_STAGE_FRAGMENT_BIT, "main",
                    vsg::ShaderModule::SPIRV(std::begin(composite_frag), std::end(composite_frag))) };
            auto raster = vsg::RasterizationState::create();
            raster->cullMode = VK_CULL_MODE_NONE;
            auto depth = vsg::DepthStencilState::create();
            depth->depthCompareOp = VK_COMPARE_OP_ALWAYS;
            auto states
                = vsg::GraphicsPipelineStates{ vsg::VertexInputState::create(), vsg::InputAssemblyState::create(),
                      raster, vsg::MultisampleState::create(), vsg::ColorBlendState::create(), depth };
            auto state = vsg::StateGroup::create();
            state->add(vsg::BindGraphicsPipeline::create(vsg::GraphicsPipeline::create(layout, stages, states)));
            state->add(vsg::BindDescriptorSet::create(VK_PIPELINE_BIND_POINT_GRAPHICS, layout.get(), 0, descriptors));
            state->addChild(vsg::Draw::create(3, 1, 0, 0));
            return state;
        }

        vsg::ref_ptr<vsg::Camera> secondary(unsigned size)
        {
            return vsg::Camera::create(
                Projection::create(), vsg::LookAt::create(), vsg::ViewportState::create(0, 0, size, size));
        }

        void mirrorCamera(vsg::Camera& camera, const vsg::LookAt& main, double height, vsg::dmat4 projection)
        {
            auto& look = static_cast<vsg::LookAt&>(*camera.viewMatrix);
            look.eye = main.eye;
            look.center = main.center;
            look.up = main.up;
            look.eye.z = 2 * height - look.eye.z;
            look.center.z = 2 * height - look.center.z;
            look.up.z = -look.up.z;
            // Reflecting the basis reverses handedness. LookAt rebuilds the
            // horizontal axis, so the sampling pass flips U to compensate.
            projection[2][0] *= -1;
            // Replace the reverse-Z near plane with the water surface. Points
            // below the surface fail z <= w even for triangles crossing it.
            const auto plane = vsg::transpose(vsg::inverse(look.transform())) * vsg::dvec4(0, 0, 1, -height);
            const auto corner
                = vsg::inverse(projection) * vsg::dvec4(plane.x < 0 ? -1. : 1., plane.y > 0 ? -1. : 1., 0., 1.);
            const double denom = vsg::dot(plane.xyz, corner.xyz) + plane.w * corner.w;
            if (denom > 1e-6)
                for (unsigned i = 0; i < 4; ++i)
                    projection[i][2] = projection[i][3] - plane[i] / denom;
            static_cast<Projection&>(*camera.projectionMatrix).mMatrix = projection;
        }

        vsg::dmat4 shadowCamera(
            vsg::Camera& camera, const vsg::dvec3& eye, vsg::dvec3 sun, double radius, unsigned resolution)
        {
            if (vsg::length(sun) < 1e-6)
                sun = { 0., 0., 1. };
            sun = vsg::normalize(sun);
            auto& look = static_cast<vsg::LookAt&>(*camera.viewMatrix);
            auto right
                = vsg::normalize(vsg::cross(sun, std::abs(sun.z) > .96 ? vsg::dvec3(0, 1, 0) : vsg::dvec3(0, 0, 1)));
            look.up = vsg::cross(right, sun);
            // Snap the light-space origin to whole texels to avoid shimmer.
            const double pitch = 2 * radius / resolution;
            look.center = eye;
            for (const auto& axis : { right, look.up })
            {
                const double pos = vsg::dot(eye, axis);
                look.center += axis * (std::round(pos / pitch) * pitch - pos);
            }
            look.eye = look.center + sun * (radius * 2);
            const auto projection
                = vsg::Orthographic::create(-radius, radius, -radius, radius, 1., radius * 4)->transform();
            static_cast<Projection&>(*camera.projectionMatrix).mMatrix = projection;
            return projection * look.transform();
        }

        void postSettings(vsg::vec4Array& data)
        {
            data[11] = vsg::vec4{ 1, 1, 0, 0 };
            data[12] = vsg::vec4{ 0, 0, 0, 0 };
            data[13] = vsg::vec4{ 0, 0, 0, 0 };
            if (!Settings::postProcessing().mEnabled)
                return;
            for (const auto& name : Settings::postProcessing().mChain.get())
            {
                auto& settings = Settings::ShaderManager::get();
                const auto value = [&](const char* uniform, float fallback) {
                    if (settings.getRoot().IsNull())
                        return fallback;
                    return settings.getValue<float>(name, uniform).value_or(fallback);
                };
                if (name == "adjustments")
                {
                    data[11].x = std::max(.01f, value("uGamma", 1));
                    data[11].y = value("uContrast", 1);
                    data[11].w = data[12].x == 0 ? 1.f : 0.f;
                }
                else if (name == "bloomlinear")
                {
                    data[12] = vsg::vec4{ value("uStrength", .25f), value("uThreshold", .35f), value("uRadius", .5f),
                        value("uGamma", 2.2f) };
                    data[13].x = value("uClamp", 1);
                    data[13].y = value("uSkyFactor", .5f);
                }
                else if (name == "debug")
                    data[11].z
                        = (settings.getRoot().IsNull() || settings.getValue<bool>(name, "uDisplayDepth").value_or(true))
                        ? value("uDepthFactor", 1)
                        : 0;
                else
                {
                    static std::set<std::string> reported;
                    if (reported.insert(name).second)
                        Log(Debug::Warning) << "VSG skipped unsupported post-processing technique " << name;
                }
            }
        }
    }

    bool VsgEffects::prepare(
        VkExtent2D extent, vsg::Camera& camera, const vsg::vec4Array& lights, const VsgExterior* exterior)
    {
        Configuration config;
        config.mWidth = extent.width;
        config.mHeight = extent.height;
        config.mWater = exterior && exterior->normals();
        const auto& water = Settings::water();
        const auto& shadows = Settings::shadows();
        config.mPost = Settings::postProcessing().mEnabled && !Settings::postProcessing().mChain.get().empty();
        if (config.mWater && water.mShader && !(*exterior->water())[3].z)
        {
            config.mDetail = water.mReflectionDetail;
            if (config.mDetail > 0)
                config.mReflection = std::clamp(water.mRttSize.get(), 1, 4096);
        }
        if (shadows.mEnableShadows && (exterior || shadows.mEnableIndoorShadows))
        {
            config.mTerrain = exterior && shadows.mTerrainShadows;
            config.mActors = shadows.mActorShadows;
            config.mPlayer = shadows.mPlayerShadows;
            config.mObjects = exterior && shadows.mObjectShadows;
            if (config.mTerrain || config.mActors || config.mObjects || config.mPlayer)
                config.mShadow = std::clamp(shadows.mShadowMapResolution.get(), 64, 4096);
        }
        const bool changed = config != mConfig;
        mConfig = config;
        if (changed)
        {
            mReflection = config.mReflection ? secondary(config.mReflection) : nullptr;
            mShadow = config.mShadow ? secondary(config.mShadow) : nullptr;
            mData = vsg::vec4Array::create(14u);
            mData->properties.dataVariance = vsg::DYNAMIC_DATA;
        }
        const float height = config.mWater ? (*exterior->water())[3].x : 0;
        mAuxiliary = {};
        if (!config.mWater && !config.mPost && !mShadow)
            return changed;
        auto& data = *mData;
        const auto& look = static_cast<const vsg::LookAt&>(*camera.viewMatrix);
        const auto inverse = vsg::inverse(look.transform());
        const auto projection = camera.projectionMatrix->transform();
        if (mReflection)
            mirrorCamera(*mReflection, look, height, projection);
        vsg::dmat4 shadow;
        float distance = shadows.mMaximumShadowMapDistance;
        if (distance <= 0)
            distance = Settings::camera().mViewingDistance;
        distance = std::max(distance, 64.f);
        if (mShadow)
            shadow = shadowCamera(*mShadow, look.eye, (inverse * vsg::dvec4(vsg::dvec3(lights[2].xyz), 0.)).xyz,
                distance, config.mShadow);
        if (mShadow && config.mObjects)
            mAuxiliary.mShadow = vsg::mat4(shadow);
        if (mReflection && config.mDetail >= 2)
            mAuxiliary.mReflection
                = vsg::mat4(mReflection->projectionMatrix->transform() * mReflection->viewMatrix->transform());
        for (unsigned i = 0; i < 4; ++i)
        {
            data[i] = vsg::vec4(inverse[i]);
            data[i + 4] = vsg::vec4(shadow[i]);
        }
        data[8] = vsg::vec4(vsg::dvec4(projection[0][0], projection[1][1], projection[3][2], -projection[2][2]));
        data[9]
            = vsg::vec4{ float(projection[2][0]), float(projection[2][1]), distance, shadows.mShadowFadeStart.get() };
        data[10] = vsg::vec4{ float(config.mWater), float(bool(mReflection)), float(water.mShader && water.mRefraction),
            float(bool(mShadow)) };
        postSettings(data);
        mData->dirty();
        return changed;
    }

    void VsgEffects::attach(const SceneGraphs& graphs, vsg::RenderGraph& output, vsg::ref_ptr<vsg::Node> background,
        vsg::ref_ptr<vsg::Camera> camera, vsg::ref_ptr<vsg::Group> scene, vsg::ref_ptr<vsg::Group> models,
        const VsgActors* actors, vsg::ref_ptr<vsg::Group> effects, const VsgExterior* exterior,
        vsg::ref_ptr<vsg::vec4Array> lights)
    {
        const auto& config = mConfig;
        if (!config.mWater && !config.mPost && !mShadow)
        {
            output.addChild(background);
            output.addChild(sceneView(camera, scene));
            return;
        }
        auto& window = *graphs.mMain.window;
        Target world(window, config.mWidth, config.mHeight);
        Image mirrorColor = world.mColor, mirrorDepth = world.mDepth, shadowDepth = world.mDepth;
        if (mReflection)
        {
            Target reflection(window, config.mReflection, config.mReflection);
            auto group = vsg::Group::create();
            group->addChild(exterior->terrain());
            if (config.mDetail >= 2)
            {
                group->addChild(models);
                group->addChild(exterior->objects());
            }
            if (config.mDetail >= 3)
            {
                group->addChild(effects);
                if (actors)
                    group->addChild(actors->objects());
            }
            if (config.mDetail >= 4 && actors)
            {
                group->addChild(actors->characters());
                group->addChild(actors->player());
            }
            reflection.mGraph->addChild(sceneView(mReflection, group, ScenePass::Reflection));
            graphs.mReflection.addChild(reflection.mGraph);
            mirrorColor = reflection.mColor;
            mirrorDepth = reflection.mDepth;
        }
        if (mShadow)
        {
            Target caster(window, config.mShadow, config.mShadow, true);
            auto group = vsg::Group::create();
            if (config.mTerrain)
                group->addChild(exterior->terrain());
            if (config.mObjects)
            {
                group->addChild(models);
                group->addChild(exterior->objects());
            }
            if (config.mObjects && actors)
                group->addChild(actors->objects());
            if (config.mActors && actors)
                group->addChild(actors->characters());
            if (config.mPlayer && actors)
                group->addChild(actors->player());
            auto view = sceneView(mShadow, group, ScenePass::Shadow);
            auto blend = vsg::ColorBlendState::create();
            blend->attachments.clear();
            view->overridePipelineStates.push_back(blend);
            caster.mGraph->addChild(view);
            graphs.mShadow.addChild(caster.mGraph);
            shadowDepth = caster.mDepth;
        }
        world.mGraph->addChild(background);
        world.mGraph->addChild(sceneView(camera, scene));
        graphs.mMain.addChild(world.mGraph);
        auto environment = config.mWater ? exterior->water() : vsg::vec4Array::create(38u, vsg::vec4{});
        auto normals = config.mWater ? exterior->normals() : world.mColor;
        auto pass = composite({ vsg::DescriptorBuffer::create(mData, 0), vsg::DescriptorBuffer::create(lights, 1),
            vsg::DescriptorBuffer::create(environment, 2), vsg::DescriptorImage::create(world.mColor, 3),
            vsg::DescriptorImage::create(world.mDepth, 4), vsg::DescriptorImage::create(mirrorColor, 5),
            vsg::DescriptorImage::create(mirrorDepth, 6), vsg::DescriptorImage::create(shadowDepth, 7),
            vsg::DescriptorImage::create(normals, 8) });
        output.addChild(sceneView(camera, pass));
        Log(Debug::Verbose) << "VSG effects: water=" << config.mWater << " reflection=" << config.mReflection
                            << " shadow=" << config.mShadow << " post=" << config.mPost;
    }
}
