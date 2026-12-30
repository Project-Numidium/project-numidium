#ifndef NUMIDIUM_MWRENDER_VSGMODELS_HPP
#define NUMIDIUM_MWRENDER_VSGMODELS_HPP

#include "vsgbounce.hpp"
#include "vsgvisibility.hpp"
#include <components/esmloader/worldcontent.hpp>
#include <functional>

#include <vsg/core/Array.h>
#include <vsg/nodes/Group.h>
#include <vsg/nodes/MatrixTransform.h>
#include <vsg/nodes/Switch.h>

#include <map>
#include <utility>

namespace Resource
{
    class NifFileManager;
    class ImageManager;
}

namespace VFS
{
    class Manager;
}

namespace MWRender
{
    class VsgModels
    {
        struct Shape
        {
            vsg::dmat4 mBind;
            std::vector<unsigned> mPath;
            vsg::ref_ptr<vsg::Node> mGeometry;
            IndirectMesh* mMesh;
            std::function<vsg::dmat4(float)> mMotion;
            uint32_t mTriangles;
            std::shared_ptr<const BounceMesh> mBounce;
        };
        struct Instance
        {
            vsg::ref_ptr<vsg::Switch> mVisible;
            std::span<const Shape> mShapes;
            struct Draw
            {
                vsg::ref_ptr<vsg::MatrixTransform> mDirect;
                uint32_t mIndex = 0;
            };
            std::vector<Draw> mDraws;
            vsg::dmat4 mPlacement;
            bool mEnabled = true;
            float mScale;
            std::vector<std::uint32_t> mNodes;
            std::vector<std::pair<size_t, size_t>> mBindings;
        };
        std::vector<std::pair<Instance*, size_t>> mAnimated;
        struct Cache;
        std::unique_ptr<Cache> mCache;
        vsg::ref_ptr<vsg::Camera> mCamera;
        vsg::ref_ptr<VsgVisibility> mVisibility;
        vsg::ref_ptr<vsg::Group> mCompute = vsg::Group::create();
        void transformDraw(Instance& instance, size_t i, const vsg::dmat4& matrix);
        std::map<VFS::Path::Normalized, std::vector<Shape>> mModels;
        std::map<std::uint32_t, Instance> mInstances;
        vsg::ref_ptr<vsg::Group> mRoot = vsg::Group::create();

    public:
        VsgModels(const VFS::Manager& vfs, Resource::NifFileManager& files,
            std::span<const EsmLoader::Placement> placements, std::string_view normalSuffix,
            vsg::ref_ptr<vsg::vec4Array> lights, vsg::ref_ptr<vsg::Camera> camera,
            Resource::ImageManager* assets = nullptr);
        ~VsgModels();
        void populate(Resource::NifFileManager& files, std::span<const EsmLoader::Placement> placements);
        void gather(VsgBounce& field) const;
        void animate(float time);
        void prepare(const AuxiliaryViews& auxiliary, unsigned slot)
        {
            if (mVisibility)
                mVisibility->prepare(auxiliary, slot);
        }
        vsg::ref_ptr<vsg::Group> compute() const { return mCompute; }

        vsg::ref_ptr<vsg::Group> root() const { return mRoot; }
        bool hasModel(std::uint32_t id) const { return mInstances.contains(id); }
        void update(std::uint32_t id, bool enabled, const Physics::Transform& pose, float scale);
        void updateParts(std::uint32_t id, std::span<const Physics::RigidState> parts);
    };
}

#endif
