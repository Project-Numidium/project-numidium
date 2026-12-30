#include "vsgpreviews.hpp"

#include "vsgviews.hpp"

#include "characterpreview.hpp"
#include "localmap.hpp"
#include "vsgactors.hpp"
#include "vsglighting.hpp"
#include "vsgscene.hpp"

#include <components/debug/debuglog.hpp>
#include <components/myguiplatform/uibatch.hpp>
#include <components/render/hierarchy.hpp>
#include <vsg/all.h>

#include <algorithm>

namespace MWRender
{
    namespace
    {
        // A map slot remains part of the frame graph between tile requests. A disabled
        // Switch hides the view from VSG's compile-context discovery on graph rebuilds.
        // Gate only recording so newly streamed objects also compile for the map view.
        struct MapPass final : vsg::Inherit<vsg::Group, MapPass>
        {
            bool mRequested = false;

            void traverse(vsg::RecordTraversal& visitor) const override
            {
                if (mRequested)
                    vsg::Group::traverse(visitor);
            }
        };

        struct PreviewProjection : vsg::Inherit<vsg::ProjectionMatrix, PreviewProjection>
        {
            vsg::dmat4 mProjection;
            vsg::dmat4 transform() const override { return mProjection; }
        };

        vsg::ref_ptr<vsg::ImageView> attachment(vsg::Device* device, unsigned width, unsigned height, bool depth)
        {
            auto image = vsg::Image::create();
            image->imageType = VK_IMAGE_TYPE_2D;
            image->mipLevels = image->arrayLayers = 1;
            image->format = depth ? VK_FORMAT_D32_SFLOAT : VK_FORMAT_R8G8B8A8_UNORM;
            image->extent = { width, height, 1 };
            image->usage = depth
                ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT
                : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
            return vsg::createImageView(device, image, depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT);
        }

        vsg::ref_ptr<vsg::RenderPass> previewPass(vsg::Device* device)
        {
            auto color = vsg::defaultColorAttachment(VK_FORMAT_R8G8B8A8_UNORM);
            color.finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            vsg::SubpassDescription subpass{};
            subpass.colorAttachments.push_back({ 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL });
            subpass.depthStencilAttachments.push_back({ 1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL });
            vsg::SubpassDependency reuse{};
            reuse.srcSubpass = VK_SUBPASS_EXTERNAL;
            reuse.dstSubpass = 0;
            reuse.srcStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
            reuse.dstStageMask
                = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
            reuse.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
            vsg::SubpassDependency ready{};
            ready.srcSubpass = 0;
            ready.dstSubpass = VK_SUBPASS_EXTERNAL;
            ready.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
            ready.dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
            ready.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
            ready.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
            return vsg::RenderPass::create(device,
                vsg::RenderPass::Attachments{ color, vsg::defaultDepthAttachment(VK_FORMAT_D32_SFLOAT) },
                vsg::RenderPass::Subpasses{ subpass }, vsg::RenderPass::Dependencies{ reuse, ready });
        }
    }

    struct VsgPreviews::Target
    {
        Render::UiTexturePtr mTexture;
        vsg::ref_ptr<vsg::ImageView> mColor;
        vsg::ref_ptr<vsg::RenderGraph> mRender = vsg::RenderGraph::create();
        vsg::ref_ptr<vsg::vec4Array> mLights = vsg::vec4Array::create(lightingVectors, vsg::vec4{});
        vsg::ref_ptr<PreviewProjection> mProjection = PreviewProjection::create();
        vsg::ref_ptr<vsg::LookAt> mLook = vsg::LookAt::create();
        VsgActors mActors{ mLights };
        bool mSeen = false;

        vsg::ref_ptr<MapPass> mMapPass;
        vsg::ref_ptr<vsg::View> mMapView;
        vsg::ref_ptr<vsg::Group> mWorld;

        Target(Render::UiTexturePtr texture, vsg::Device* device, unsigned w, unsigned h)
            : mTexture(texture)
        {
            mColor = attachment(device, w, h, false);
            auto depth = attachment(device, w, h, true);
            mRender->framebuffer
                = vsg::Framebuffer::create(previewPass(device), vsg::ImageViews{ mColor, depth }, w, h, 1);
            mRender->renderArea = { { 0, 0 }, { w, h } };
            mRender->windowResizeHandler = {};
            mRender->clearValues.resize(2);
        }

        Target(vsg::Device* device, unsigned width, const VsgScene& scene, const Target* shared)
            : Target({}, device, width, width)
        {
            mWorld = scene.root();
            mMapPass = MapPass::create();
            mMapPass->addChild(mRender);
            auto camera = vsg::Camera::create(mProjection, mLook, vsg::ViewportState::create(0, 0, width, width));
            mMapView = sceneView(camera, scene.mapRoot(), ScenePass::Map);
            if (shared)
                mMapView->share(*shared->mMapView);
            mRender->addChild(mMapView);
        }

        void setTile(Render::UiTexturePtr texture, const MapView& map)
        {
            mTexture = texture;
            mMapPass->mRequested = true;
            PreviewView view{};
            view.mProjection = map.mProjection;
            view.mView = map.mView;
            view.mClear = { 0, 0, 0, 1 };
            setCamera(view);

            Log(Debug::Verbose) << "VSG local map tile: " << map.mWidth;
        }

        Target(Render::UiTexturePtr texture, vsg::Device* device, const PreviewView& view)
            : Target(texture, device, view.mWidth, view.mHeight)
        {
            const auto w = view.mWidth, h = view.mHeight;
            mLights->properties.dataVariance = vsg::DYNAMIC_DATA;
            auto camera = vsg::Camera::create(mProjection, mLook, vsg::ViewportState::create(0, 0, w, h));
            mRender->addChild(sceneView(camera, unshadowedView(mActors.root())));
            Log(Debug::Verbose) << "VSG actor preview: " << w << "x" << h;
        }

        void setCamera(const PreviewView& view)
        {
            const auto pose = glm::inverse(glm::dmat4(view.mView));
            const auto eye = pose[3];
            const auto center = eye - pose[2];
            const auto up = pose[1];
            mLook->eye.set(eye.x, eye.y, eye.z);
            mLook->center.set(center.x, center.y, center.z);
            mLook->up.set(up.x, up.y, up.z);
            // Preserve the UI texture's bottom-left convention and map clip Z to reverse depth.
            auto& p = mProjection->mProjection;
            for (int i = 0; i < 4; ++i)
            {
                for (int j = 0; j < 4; ++j)
                    p[i][j] = view.mProjection[i][j];
                p[i][2] = (p[i][3] - p[i][2]) * 0.5;
                mRender->clearValues[0].color.float32[i] = view.mClear[i];
            }
        }

        bool update(const PreviewView& view, unsigned frame)
        {
            mSeen = true;
            setCamera(view);
            auto& data = *mLights;
            const auto direction = view.mView * view.mDirection;
            data[0] = vsg::vec4{ view.mAmbient.r, view.mAmbient.g, view.mAmbient.b, 1 };
            data[1] = vsg::vec4{ view.mDiffuse.r, view.mDiffuse.g, view.mDiffuse.b, 1 };
            data[2] = vsg::vec4{ direction.x, direction.y, direction.z, 0 };
            data[4] = vsg::vec4{ 1e6f, 2e6f, 0, 0 };
            mLights->dirty();
            return mActors.update(view.mSource->sample({ frame, 0., 0., false }), VsgActors::Mode::Preview);
        }
    };

    bool VsgPreviews::needsMap() const
    {
        for (const auto& target : mMapSlots)
            if (target->mMapPass->mRequested)
                return true;
        return false;
    }

    bool VsgPreviews::update(
        vsg::Window& window, const VsgScene* scene, std::span<const MyGUIPlatform::Batch> batches, unsigned frame)
    {
        bool changed
            = std::erase_if(mMapSlots, [&](const auto& slot) { return !scene || slot->mWorld != scene->root(); }) != 0;
        for (auto& [texture, target] : mTargets)
            target->mSeen = false;
        // Keep the compiled views when the minimap crosses a tile boundary.
        // Reserve existing references before assigning any free slot.
        for (auto& slot : mMapSlots)
        {
            slot->mMapPass->mRequested = false;
            if (slot->mTexture
                && std::ranges::none_of(batches, [&](const auto& batch) { return batch.mTexture == slot->mTexture; }))
                slot->mTexture.reset();
        }
        for (const auto& batch : batches)
        {
            if (!batch.mTexture || batch.mTexture->mImage)
                continue;
            if (auto* map = dynamic_cast<const MapView*>(batch.mTexture.get()))
            {
                if (!scene)
                    continue;
                if (find(batch.mTexture.get()))
                    continue;
                const auto matches = [&](const auto& slot) { return slot->mColor->image->extent.width == map->mWidth; };
                auto available = std::ranges::find_if(
                    mMapSlots, [&](const auto& slot) { return !slot->mTexture && matches(slot); });
                if (available == mMapSlots.end())
                {
                    const auto old = std::ranges::find_if(mMapSlots, matches);
                    const auto* shared = old == mMapSlots.end() ? nullptr : old->get();
                    mMapSlots.push_back(
                        std::make_shared<Target>(window.getDevice().get(), map->mWidth, *scene, shared));
                    available = std::prev(mMapSlots.end());
                    changed = true;
                }
                (*available)->setTile(batch.mTexture, *map);
                continue;
            }
            auto view = describePreview(*batch.mTexture);
            if (!view)
                continue;
            auto& target = mTargets[batch.mTexture.get()];
            if (!target)
            {
                target = std::make_shared<Target>(batch.mTexture, window.getDevice().get(), *view);
                changed = true;
            }
            if (!target->mSeen)
                changed |= target->update(*view, frame);
        }
        // A corner can expose four tiles at once. Bound the spare image
        // budget and release extra views after large map requests.
        if (!mMapSlots.empty())
        {
            const auto width = mMapSlots.front()->mColor->image->extent.width;
            const size_t reserve = width <= 512 ? 4 : 1;
            while (mMapSlots.size() < reserve)
            {
                mMapSlots.push_back(
                    std::make_shared<Target>(window.getDevice().get(), width, *scene, mMapSlots.front().get()));
                changed = true;
            }
            for (size_t i = mMapSlots.size(); i > 0 && mMapSlots.size() > reserve; --i)
                if (!mMapSlots[i - 1]->mTexture)
                {
                    mMapSlots.erase(mMapSlots.begin() + (i - 1));
                    changed = true;
                }
        }
        return std::erase_if(mTargets, [](const auto& entry) { return !entry.second->mSeen; }) != 0 || changed;
    }

    void VsgPreviews::attach(vsg::CommandGraph& graph) const
    {
        for (const auto& slot : mMapSlots)
            graph.addChild(slot->mMapPass);
        for (const auto& [texture, target] : mTargets)
            graph.addChild(target->mRender);
    }

    vsg::ref_ptr<vsg::ImageView> VsgPreviews::find(const Render::UiTexture* texture) const
    {
        for (const auto& slot : mMapSlots)
            if (slot->mTexture.get() == texture)
                return slot->mColor;
        if (auto it = mTargets.find(texture); it != mTargets.end())
            return it->second->mColor;
        return {};
    }
}
