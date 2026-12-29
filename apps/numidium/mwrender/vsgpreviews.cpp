#include "vsgpreviews.hpp"

#include "vsgviews.hpp"

#include "characterpreview.hpp"
#include "localmap.hpp"
#include "vsgactors.hpp"
#include "vsgscene.hpp"

#include <components/debug/debuglog.hpp>
#include <components/misc/convert.hpp>
#include <components/render/hierarchy.hpp>
#include <vsg/all.h>

namespace MWRender
{
    namespace
    {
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
        osg::ref_ptr<osg::Texture2D> mTexture;
        vsg::ref_ptr<vsg::ImageView> mColor;
        vsg::ref_ptr<vsg::RenderGraph> mRender = vsg::RenderGraph::create();
        vsg::ref_ptr<vsg::vec4Array> mLights = vsg::vec4Array::create(261U, vsg::vec4{});
        vsg::ref_ptr<PreviewProjection> mProjection = PreviewProjection::create();
        vsg::ref_ptr<vsg::LookAt> mLook = vsg::LookAt::create();
        VsgActors mActors{ mLights };
        bool mSeen = false;

        vsg::ref_ptr<vsg::Switch> mOnce;
        vsg::ref_ptr<vsg::Group> mWorld;

        Target(osg::Texture2D* texture, vsg::Device* device, unsigned w, unsigned h)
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

        Target(osg::Texture2D* texture, vsg::Device* device, const MapView& map, const VsgScene& scene)
            : Target(texture, device, map.mSize, map.mSize)
        {
            mWorld = scene.root();
            mOnce = vsg::Switch::create();
            mOnce->addChild(true, mRender);
            PreviewView view{};
            view.mProjection = Misc::Convert::toGlm(map.mProjection);
            view.mView = Misc::Convert::toGlm(map.mView);
            view.mClear = { 0, 0, 0, 1 };
            setCamera(view);
            auto camera
                = vsg::Camera::create(mProjection, mLook, vsg::ViewportState::create(0, 0, map.mSize, map.mSize));
            mRender->addChild(sceneView(camera, scene.mapRoot(), ScenePass::Map));
            Log(Debug::Verbose) << "VSG local map tile: " << map.mSize;
        }

        Target(osg::Texture2D* texture, vsg::Device* device, const PreviewView& view)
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
        for (const auto& [texture, target] : mTargets)
            if (target->mOnce && target->mOnce->children.front().mask)
                return true;
        return false;
    }

    bool VsgPreviews::update(
        vsg::Window& window, const VsgScene* scene, std::span<const MyGUIPlatform::Batch> batches, unsigned frame)
    {
        bool changed = false;
        for (auto& [texture, target] : mTargets)
        {
            target->mSeen = false;
            if (target->mOnce)
                target->mOnce->setAllChildren(false);
        }
        for (const auto& batch : batches)
        {
            if (!batch.mTexture || batch.mTexture->getImage())
                continue;
            if (auto* map = dynamic_cast<MapView*>(batch.mTexture->getUserData()))
            {
                if (!scene)
                    continue;
                auto& tile = mTargets[batch.mTexture.get()];
                if (!tile || tile->mWorld != scene->root())
                {
                    tile = std::make_shared<Target>(batch.mTexture.get(), window.getDevice().get(), *map, *scene);
                    changed = true;
                }
                tile->mSeen = true;
                continue;
            }
            auto view = describePreview(*batch.mTexture);
            if (!view)
                continue;
            auto& target = mTargets[batch.mTexture.get()];
            if (!target)
            {
                target = std::make_shared<Target>(batch.mTexture.get(), window.getDevice().get(), *view);
                changed = true;
            }
            if (!target->mSeen)
                changed |= target->update(*view, frame);
        }
        return std::erase_if(mTargets, [](const auto& entry) { return !entry.second->mSeen; }) != 0 || changed;
    }

    void VsgPreviews::attach(vsg::CommandGraph& graph) const
    {
        for (const auto& [texture, target] : mTargets)
            if (target->mOnce)
                graph.addChild(target->mOnce);
            else
                graph.addChild(target->mRender);
    }

    vsg::ref_ptr<vsg::ImageView> VsgPreviews::find(osg::Texture2D* texture) const
    {
        if (auto it = mTargets.find(texture); it != mTargets.end())
            return it->second->mColor;
        return {};
    }
}
