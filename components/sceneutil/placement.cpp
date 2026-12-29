#include "placement.hpp"
#include <components/misc/bounds.hpp>

#include <components/render/hierarchy.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <atomic>

namespace SceneUtil
{
    namespace
    {
        std::atomic_uint64_t sNextId{ 1 };

        template <class Visit>
        void walk(const Placement& root, unsigned mask, const glm::dmat4& parent, const Visit& visit)
        {
            if (!(root.getNodeMask() & mask))
                return;
            const auto world = parent * root.matrix();
            if (const auto* model = root.staticModel())
                visit(*model, world);
            for (const auto& child : root.children())
                walk(*child, mask, world, visit);
        }

        bool overlaps(
            const Render::StaticModel& model, const glm::dmat4& world, const glm::dvec3& from, const glm::dvec3& ray)
        {
            const glm::dvec3 center(world * glm::dvec4((model.mMin + model.mMax) * .5, 1.));
            const auto extent = (model.mMax - model.mMin) * .5;
            const auto half = glm::abs(glm::dvec3(world[0])) * extent.x + glm::abs(glm::dvec3(world[1])) * extent.y
                + glm::abs(glm::dvec3(world[2])) * extent.z + glm::dvec3(.001);
            double lo = 0, hi = 1;
            for (int i = 0; i < 3; ++i)
            {
                const auto delta = center[i] - from[i];
                if (ray[i] == 0)
                {
                    if (std::abs(delta) > half[i])
                        return false;
                    continue;
                }
                const auto a = (delta - half[i]) / ray[i], b = (delta + half[i]) / ray[i];
                lo = std::max(lo, std::min(a, b));
                hi = std::min(hi, std::max(a, b));
                if (lo > hi)
                    return false;
            }
            return true;
        }
    }

    Placement::Placement()
        : mId(sNextId.fetch_add(1, std::memory_order_relaxed))
    {
    }

    const glm::dmat4& Placement::matrix() const
    {
        if (!mMatrix)
        {
            const auto& q = mAttitude;
            mMatrix = glm::scale(glm::translate(glm::dmat4(1.), glm::dvec3(mPosition.x(), mPosition.y(), mPosition.z()))
                    * glm::mat4_cast(glm::dquat(q.w(), q.x(), q.y(), q.z())),
                glm::dvec3(mScale.x(), mScale.y(), mScale.z()));
        }
        return *mMatrix;
    }

    void Placement::setStaticModel(std::shared_ptr<const Render::StaticModel> model, bool present)
    {
        if (model && mModel != model)
            mFirst = sNextId.fetch_add(model->mScene.mNodes.size(), std::memory_order_relaxed);
        mModel = std::move(model);
        mPresent = present;
    }

    void Placement::addChild(const PlacementPtr& child)
    {
        if (!child)
            throw std::invalid_argument("Empty placement");
        std::vector<const Placement*> pending{ child.get() };
        while (!pending.empty())
        {
            const auto* p = pending.back();
            pending.pop_back();
            if (p == this)
                throw std::invalid_argument("Placement cycle");
            for (const auto& next : p->children())
                pending.push_back(next.get());
        }
        if (std::ranges::find(mChildren, child) == mChildren.end())
            mChildren.push_back(child);
    }

    void Placement::removeChild(const PlacementPtr& child)
    {
        std::erase(mChildren, child);
    }

    Misc::Boundsf Placement::bounds(unsigned mask) const
    {
        Misc::Boundsf box;
        walk(*this, mask, glm::dmat4(1.), [&](const auto& model, const auto& world) {
            for (int i = 0; i < 8; ++i)
            {
                const auto& a = model.mMin;
                const auto& b = model.mMax;
                const auto p = world * glm::dvec4(i & 1 ? b.x : a.x, i & 2 ? b.y : a.y, i & 4 ? b.z : a.z, 1.);
                box.expandBy(Misc::Vec3f(static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z)));
            }
        });
        return box;
    }

    std::optional<Render::MeshHit> Placement::pick(const glm::dvec3& from, const glm::dvec3& to, unsigned mask) const
    {
        std::optional<Render::MeshHit> hit;
        walk(*this, mask, glm::dmat4(1.), [&](const auto& model, const auto& world) {
            if (!overlaps(model, world, from, to - from))
                return;
            if (auto candidate = Render::pick(model.mScene, from, to, world, mask);
                candidate && (!hit || candidate->mFraction < hit->mFraction))
                hit = std::move(candidate);
        });
        return hit;
    }

    struct PlacementSource::Impl
    {
        struct Entry
        {
            PlacementPtr mPlacement;
            size_t mParent, mIndex;
            std::shared_ptr<const Render::StaticModel> mModel;
        };
        std::vector<PlacementPtr> mRoots;
        struct Frozen
        {
            glm::dmat4 mLocal;
            unsigned mMask;
            std::uint64_t mId, mFirst;
        };
        std::vector<Frozen> mFrozen;
        std::vector<Entry> mActive, mNext;
        Render::Hierarchy mScene;
        bool mExport = false;

        void append(const PlacementPtr& p, size_t parent)
        {
            const size_t slot = mNext.size();
            mNext.push_back({ p, parent, 0, p->mPresent || mExport ? p->mModel : nullptr });
            for (const auto& child : p->children())
                append(child, slot);
        }

        void rebuild()
        {
            auto& nodes = mScene.mNodes;
            nodes.clear();
            mScene.mRoots.clear();
            for (auto& e : mActive)
            {
                e.mIndex = nodes.size();
                if (e.mParent == Render::NoParent)
                    mScene.mRoots.push_back(e.mIndex);
                else
                    nodes[mActive[e.mParent].mIndex].mChildren.push_back({ e.mIndex });
                auto& placement = nodes.emplace_back();
                const auto* frozen = mFrozen.empty() ? nullptr : &mFrozen[&e - mActive.data()];
                placement.mId = frozen ? frozen->mId : e.mPlacement->mId;
                if (!e.mModel)
                    continue;
                const auto first = nodes.size();
                for (const auto i : e.mModel->mScene.mRoots)
                    placement.mChildren.push_back({ first + i });
                for (const auto& src : e.mModel->mScene.mNodes)
                {
                    auto& dst = nodes.emplace_back();
                    dst.mId = (frozen ? frozen->mFirst : e.mPlacement->mFirst) + nodes.size() - first - 1;
                    dst.mAttachment = src.mAttachment;
                    dst.mAbsolute = src.mAbsolute;
                    dst.mMesh = src.mMesh;
                    if (src.mSurface)
                        dst.mSurface = std::make_unique<Render::Surface>(*src.mSurface);
                    for (const auto& edge : src.mChildren)
                        dst.mChildren.push_back({ first + edge.mIndex, edge.mEnabled });
                }
            }
        }

        void refresh(unsigned frame)
        {
            for (const auto& e : mActive)
            {
                auto& p = mScene.mNodes[e.mIndex];
                const auto* frozen = mFrozen.empty() ? nullptr : &mFrozen[&e - mActive.data()];
                p.mLocal = frozen ? frozen->mLocal : e.mPlacement->matrix();
                p.mMask = frozen ? frozen->mMask : e.mPlacement->getNodeMask();
                if (!e.mModel)
                    continue;
                const auto& model = *e.mModel;
                if (!frozen && !mExport && (p.mMask & mScene.mMask))
                    model.mLastVisible = frame;
                for (size_t i = 0; i < model.mScene.mNodes.size(); ++i)
                {
                    const auto& src = model.mScene.mNodes[i];
                    auto& dst = mScene.mNodes[e.mIndex + 1 + i];
                    dst.mLocal = src.mLocal;
                    dst.mMask = src.mMask;
                    dst.mLight = src.mLight;
                    if (src.mSurface && src.mSurface->animated())
                        *dst.mSurface = *src.mSurface;
                    for (size_t j = 0; j < src.mChildren.size(); ++j)
                        dst.mChildren[j].mEnabled = src.mChildren[j].mEnabled;
                    if (src.mParticles)
                    {
                        if (!dst.mParticles)
                            dst.mParticles = std::make_unique<std::vector<Render::Particle>>();
                        *dst.mParticles = *src.mParticles;
                    }
                    if (src.mDeformation)
                    {
                        if (!dst.mDeformation)
                            dst.mDeformation = std::make_unique<Render::Deformation>();
                        *dst.mDeformation = *src.mDeformation;
                    }
                }
            }
            for (auto i : mScene.mRoots)
                mScene.mNodes[i].mBounds.mRadius = -1.;
            if (!mFrozen.empty())
                return; // Paged draws use their own mesh and region bounds.
            for (const auto& e : mActive)
                if (e.mParent == Render::NoParent)
                {
                    auto box = e.mPlacement->bounds(mScene.mMask);
                    if (box.valid())
                    {
                        const auto c = box.center();
                        mScene.mNodes[e.mIndex].mBounds = { glm::dvec3(c.x(), c.y(), c.z()), box.radius() };
                    }
                }
        }
    };

    std::function<Render::Hierarchy()> PlacementSource::capturePages(
        std::span<const PlacementPtr> roots, unsigned frame, unsigned mask)
    {
        auto state = std::make_shared<Impl>();
        state->mScene.mMask = mask;
        for (const auto& root : roots)
            state->append(root, Render::NoParent);
        state->mActive.swap(state->mNext);
        state->mFrozen.reserve(state->mActive.size());
        for (auto& entry : state->mActive)
        {
            const auto p = std::move(entry.mPlacement);
            if (entry.mModel && (p->mMask & mask))
                entry.mModel->mLastVisible = frame;
            state->mFrozen.push_back({ p->matrix(), p->mMask, p->mId, p->mFirst });
        }
        return [state = std::move(state)] {
            state->rebuild();
            state->refresh(0);
            return std::move(state->mScene);
        };
    }

    PlacementSource::PlacementSource()
        : mImpl(std::make_unique<Impl>())
    {
    }
    PlacementSource::~PlacementSource() = default;
    void PlacementSource::setRoots(std::span<const PlacementPtr> roots, unsigned mask)
    {
        mImpl->mRoots.assign(roots.begin(), roots.end());
        mImpl->mScene.mMask = mask;
    }

    const Render::Hierarchy& PlacementSource::sample(Render::FrameTime time)
    {
        auto& d = *mImpl;
        for (const auto& p : d.mRoots)
            d.append(p, Render::NoParent);
        if (!std::ranges::equal(d.mActive, d.mNext, [](const auto& a, const auto& b) {
                return a.mPlacement == b.mPlacement && a.mModel == b.mModel && a.mParent == b.mParent;
            }))
        {
            d.mActive.swap(d.mNext);
            d.rebuild();
        }
        d.mNext.clear();
        d.refresh(time.mFrame);
        return d.mScene;
    }

    const Placement* PlacementSource::source(size_t index) const
    {
        if (index >= mImpl->mScene.mNodes.size())
            return nullptr;
        const auto& entries = mImpl->mActive;
        const auto it = std::ranges::upper_bound(entries, index, {}, &Impl::Entry::mIndex);
        return it == entries.begin() ? nullptr : std::prev(it)->mPlacement.get();
    }

    Render::HierarchySnapshot PlacementSource::snapshot()
    {
        mImpl->mExport = true;
        sample({});
        mImpl->mExport = false;
        Render::HierarchySnapshot out;
        out.mScene = std::move(mImpl->mScene);
        out.mInfo.resize(out.mScene.mNodes.size());
        for (const auto& e : mImpl->mActive)
        {
            out.mInfo[e.mIndex].mType = "Placement";
            if (!e.mModel)
                continue;
            for (size_t i = 0; i < e.mModel->mScene.mNodes.size(); ++i)
            {
                const auto& node = e.mModel->mScene.mNodes[i];
                auto& info = out.mInfo[e.mIndex + i + 1];
                if (i < e.mModel->mNames.size())
                    info.mName = e.mModel->mNames[i];
                info.mType = node.mMesh ? "Mesh" : "Node";
                if (node.mMesh)
                {
                    info.mVertices = static_cast<unsigned>(node.mMesh->mPositions.size());
                    info.mPrimitives = static_cast<unsigned>(node.mMesh->mIndices.size() / 3);
                }
            }
        }
        mImpl->mActive.clear();
        return out;
    }
}
