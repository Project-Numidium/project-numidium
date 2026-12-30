#ifndef NUMIDIUM_MWRENDER_VSGEFFECTS_HPP
#define NUMIDIUM_MWRENDER_VSGEFFECTS_HPP

#include "nfx.hpp"
#include "vsgvisibility.hpp"
#include <components/render/lighting.hpp>
#include <memory>
#include <vector>
#include <vsg/state/DescriptorBuffer.h>
#include <vsg/state/ImageInfo.h>

#include <vsg/app/Camera.h>
#include <vsg/app/CommandGraph.h>
#include <vsg/app/RenderGraph.h>

namespace MWRender
{
    class VsgExterior;
    class VsgActors;

    // Scene passes only. The final presentation graph draws the HUD after these.
    class VsgEffects
    {
        struct Configuration
        {
            unsigned mWidth = 0, mHeight = 0;
            unsigned mReflection = 0, mReflectionExtent = 0, mShadow = 0;
            unsigned mCascades = 0, mSpotShadows = 0, mSkyWidth = 0, mSkyHeight = 0;
            float mBias = 0, mSlope = 0;
            bool mCullFront = false;
            int mDetail = 0;
            bool mRain = false;
            bool mWater = false, mObjects = false, mActors = false, mPlayer = false, mTerrain = false;
            bool mHdr = false;
            bool mBloom = false;
            bool mMeter = false;
            bool mProbe = false;
            bool mDiffuseBounce = false;
            unsigned mTraceQuality = 0;
            unsigned mCloudSize = 0;
            unsigned mVolumeQuality = 0;
            bool mScatter = false, mSunVolume = false;
            bool mSeparateDepth = false;
            std::vector<std::shared_ptr<const EffectProgram>> mPrograms;
            bool mPost = false;
            bool mTemporal = false;
            bool mAccumulate = false;
            bool mDetailFilter = false;
            unsigned mOutputWidth = 0, mOutputHeight = 0;
            bool offscreen() const
            {
                return mSeparateDepth || mHdr || mWater || mPost || mShadow || mTemporal
                    || mOutputWidth != mWidth || mOutputHeight != mHeight;
            }
            bool operator==(const Configuration&) const = default;
        } mConfig;

        void prepareSpotlights(std::span<const Render::ViewLight> lights, float strength, const vsg::dmat4& inverse);

        struct ShadowCache;
        std::shared_ptr<ShadowCache> mCache;
        vsg::ref_ptr<vsg::Camera> mReflection;
        unsigned mMirrorFrames = 0, mMirrorSkipped = 0;
        double mMirrorCoverage = 0;
        vsg::ref_ptr<vsg::Camera> mRainCamera;
        std::vector<vsg::ref_ptr<vsg::Camera>> mCascades, mSpotCameras;
        vsg::ref_ptr<vsg::vec4Array> mViewData, mMirrorData, mForegroundData;
        vsg::ref_ptr<vsg::vec4Array> mData;
        std::vector<vsg::ref_ptr<vsg::vec4Array>> mParameters;
        AuxiliaryViews mAuxiliary;
        const vsg::ImageInfo* mBoundSurface = nullptr;
        vsg::dmat4 mPreviousClip;
        vsg::dvec3 mPreviousEye, mPreviousForward{};
        double mPreviousTime = 0;
        vsg::dvec2 mWindOffset{};
        vsg::dvec3 mMistOffset{};
        double mCloudTime = 0;
        double mPreviousScale = 0;
        bool mPreviousUnderwater = false;

    public:
        vsg::ref_ptr<vsg::DescriptorBuffer> mBounceField;
        static constexpr VkFormat hdrFormat = VK_FORMAT_R16G16B16A16_SFLOAT;
        void report(Misc::Performance& stats) const;
        void invalidateShadows();
        bool prepare(VkExtent2D extent, vsg::Camera& camera, const vsg::dvec3& lightDirection,
            const VsgExterior* exterior, const Render::LightingProfile& profile, bool separateDepth,
            const EffectChain& effects, double time, const vsg::dvec3& jitter,
            std::span<const Render::ViewLight> lights, bool shadowSpots);
        const AuxiliaryViews& auxiliary() const { return mAuxiliary; }
        void attach(const SceneGraphs& graphs, vsg::RenderGraph& output, vsg::ref_ptr<vsg::Camera> camera,
            vsg::ref_ptr<vsg::Group> scene, vsg::ref_ptr<vsg::Group> models, const VsgActors* actors,
            vsg::ref_ptr<vsg::Group> effects, const VsgExterior* exterior, vsg::ref_ptr<vsg::vec4Array> lights);
    };
}
#endif
