#include "interiorscene.hpp"

#include <components/debug/debuglog.hpp>
#include <components/esmloader/interior.hpp>
#include <components/esmloader/worldcontent.hpp>
#include <components/render/hierarchy.hpp>

#include <stdexcept>

namespace MWRender
{
    struct InteriorScene::Impl
    {
        struct Actors final : Render::SceneSource
        {
            Render::Hierarchy mScene;
            const Render::Hierarchy& sample(Render::FrameTime) override { return mScene; }
        };

        InteriorPresenter& mPresenter;
        std::shared_ptr<Actors> mActors;
        std::shared_ptr<InteriorLayer> mLayer;
        bool mAttached = false;

        explicit Impl(InteriorPresenter& presenter)
            : mPresenter(presenter)
        {
        }
    };

    InteriorScene::InteriorScene(InteriorPresenter& presenter, Resource::ResourceSystem& resources,
        const EsmLoader::CellContent& cell, const EsmLoader::Interior& interior, std::string_view normalMapPattern)
        : mImpl(std::make_unique<Impl>(presenter))
    {
        mImpl->mLayer = mImpl->mPresenter.prepareInterior(resources, cell, interior, normalMapPattern);
        if (!mImpl->mLayer)
            throw std::runtime_error("Failed to prepare interior scene");
        Log(Debug::Info) << "Prepared interior " << cell.mCellName << " with " << cell.mPlacements.size()
                         << " models and " << interior.mLights.size() << " lights";
    }

    void InteriorScene::drawCollision(const Physics::Scene& scene)
    {
        mImpl->mLayer->drawCollision(scene);
    }

    Render::Hierarchy& InteriorScene::actorRoot()
    {
        if (!mImpl->mActors)
        {
            mImpl->mActors = std::make_shared<Impl::Actors>();
            mImpl->mLayer->setActors(mImpl->mActors);
        }
        return mImpl->mActors->mScene;
    }

    void InteriorScene::attach()
    {
        if (mImpl->mAttached)
            throw std::logic_error("Interior scene already attached");
        mImpl->mPresenter.showInterior(mImpl->mLayer);
        mImpl->mAttached = true;
    }

    InteriorScene::~InteriorScene()
    {
        // The presenter holds a weak reference. Releasing this layer must not detach a newer cell.
        if (mImpl->mAttached)
            Log(Debug::Verbose) << "Detached interior scene";
    }

    void InteriorScene::update(std::uint32_t id, bool enabled, const Physics::Transform& transform)
    {
        mImpl->mLayer->update(id, enabled, transform);
    }

    void InteriorScene::updateParts(std::uint32_t id, std::span<const Physics::RigidState> parts)
    {
        mImpl->mLayer->updateParts(id, parts);
    }

    void InteriorScene::setCamera(const Render::CameraView& view, Render::Perspective projection)
    {
        if (projection.mWidth > 0 && projection.mHeight > 0)
            mImpl->mLayer->setCamera(view, projection);
    }
}
