#ifndef NUMIDIUM_MWRENDER_VSGVISIBILITY_HPP
#define NUMIDIUM_MWRENDER_VSGVISIBILITY_HPP

#include "vsgviews.hpp"
#include <components/misc/performance.hpp>

#include <array>
#include <optional>
#include <span>
#include <vsg/app/Camera.h>
#include <vsg/maths/box.h>
#include <vsg/nodes/VertexIndexDraw.h>
#include <vsg/state/ComputePipeline.h>
#include <vsg/state/DescriptorSet.h>

namespace MWRender
{
    struct AuxiliaryViews
    {
        std::optional<vsg::mat4> mReflection;
        std::array<std::optional<vsg::mat4>, maxCascades> mCascades;
        std::optional<float> mWaterHeight;
        bool mAbove = false;
        bool mMap = false;
        Misc::Performance* mStats = nullptr;
        bool operator==(const AuxiliaryViews&) const = default;
    };

    vsg::dsphere worldBound(const vsg::dsphere& sphere, const vsg::dmat4& matrix);

    struct IndirectMesh final : vsg::Inherit<vsg::VertexIndexDraw, IndirectMesh>
    {
        struct Face
        {
            vsg::vec4 a, b, c;
        };
        std::vector<Face> mFaces;
        vsg::dsphere mSphere;
        vsg::ref_ptr<vsg::Buffer> mTransforms, mCommands;
        VkDeviceSize mTransformOffset = 0, mCommandOffset = 0;
        VkDeviceSize mTransformStride = 0, mCommandStride = 0;

        PFN_vkCmdDrawIndexedIndirectCountKHR mDrawCompact = nullptr;
        VkDeviceSize mCountOffset = 0;
        uint32_t mDrawCount = 1, mDrawLimit = 1;
        void assignPageGeometry(const vsg::BufferInfoList& vertices, vsg::ref_ptr<vsg::BufferInfo> elements)
        {
            arrays = vertices;
            indices = elements;
            indexType = VK_INDEX_TYPE_UINT32;
        }

        void occluders(const vsg::vec3Array& vertices, const vsg::ushortArray& elements, float winding);
        void occluders(const vsg::vec3Array& vertices, const vsg::uintArray& elements, uint32_t first, uint32_t length);
        void record(vsg::CommandBuffer& command) const override;
    };

    // Compiled before the main render pass. Only the placement records that
    // have moved or changed visibility since the last submission are uploaded.
    class VsgVisibility final : public vsg::Inherit<vsg::Command, VsgVisibility>
    {
        struct Instance
        {
            vsg::mat4 mMatrix;
            vsg::vec4 mSphere;
            vsg::uivec4 mBatch;
        };
        struct Params
        {
            vsg::mat4 mClip;
            uint32_t mBatches, mFaces, mPass, mTransformBase, mDrawBase, mPageCount, mInstanceCount, mView, mCounter,
                mCountBase;
        };
        struct Page
        {
            vsg::vec4 mSphere;
            std::array<uint32_t, 12> mVisible{};
        };
        // The command graphs record concurrently. Each color view writes its own
        // host-coherent sort list in the frame slot that has passed its fence.
        vsg::ref_ptr<vsg::Buffer> mOrder, mCommands;
        vsg::ref_ptr<vsg::DeviceMemory> mMemory;
        vsg::uivec4* mMapped = nullptr;
        uint32_t mBlendCount = 0;
        unsigned mSlot = 0;
        uint32_t orderBase(unsigned view) const;
        uint32_t commandBase(unsigned view) const;
        std::vector<Page> mPages;
        std::vector<vsg::dbox> mBounds;
        PFN_vkCmdDrawIndexedIndirectCountKHR mDrawCompact;
        uint32_t mCountBase = 0;
        uint32_t mBatches = 0;
        vsg::ref_ptr<vsg::Camera> mCamera;
        vsg::mat4 mClip;
        AuxiliaryViews mAuxiliary;
        vsg::ref_ptr<vsg::ComputePipeline> mPipeline;
        vsg::ref_ptr<vsg::DescriptorSet> mSet;
        vsg::ref_ptr<vsg::Buffer> mInput, mDepth, mRegions;
        std::vector<vsg::ref_ptr<IndirectMesh>> mMeshes;
        std::vector<Instance> mInstances;
        mutable std::vector<IndirectMesh::Face> mFaces;
        mutable std::vector<uint32_t> mDirty;
        uint32_t mFaceCount = 0;
        uint32_t mNext = 0;
        // Only a submitted, immutable page selection can seed its successor.
        mutable vsg::ref_ptr<const VsgVisibility> mPrevious;
        mutable bool mInitial = true;
        mutable bool mViewsChanged = true;
        bool mOcclusion;
        bool mMeasureOcclusion;
        bool mMeasureDraws = false;
        mutable std::array<bool, 2> mPending{};
        std::optional<vsg::uivec4> mCounts;
        uint64_t mRejected = 0;
        uint32_t mSamples = 0;
        uint32_t counter() const { return (mRegions ? 4 * (1 + mBlendCount) : 0) + mSlot; }

    public:
        VsgVisibility(vsg::ref_ptr<vsg::Camera> camera, const VsgVisibility* previous,
            PFN_vkCmdDrawIndexedIndirectCountKHR drawCompact = nullptr);
        ~VsgVisibility() override;
        void prepare(const AuxiliaryViews& auxiliary, unsigned slot = 0);
        void order(unsigned view, uint32_t first, std::span<const vsg::uivec4> keys);
        void drawOrdered(vsg::CommandBuffer& command, unsigned view, uint32_t first, uint32_t count) const;
        uint32_t batchIndex() const { return mBatches - 1; }
        void pageRun(
            IndirectMesh& draw, uint32_t page, uint32_t firstIndex, uint32_t indices, uint32_t count, bool blend);
        void batch(IndirectMesh& mesh, uint32_t count);
        const vsg::mat4& transform(uint32_t index) const { return mInstances[index].mMatrix; }
        uint32_t add(const IndirectMesh& mesh, const vsg::dmat4& matrix);
        void update(uint32_t index, const vsg::dsphere& sphere, const vsg::dmat4& matrix, bool enabled);
        void compile(vsg::Context& context) override;
        void record(vsg::CommandBuffer& command) const override;
    };
}
#endif
