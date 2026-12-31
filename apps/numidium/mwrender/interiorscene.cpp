#include "interiorscene.hpp"

#include <components/debug/debuglog.hpp>
#include <components/esmloader/interior.hpp>
#include <components/esmloader/worldcontent.hpp>

#include <stdexcept>

namespace MWRender
{
    struct InteriorScene::Impl
    {
        WorldPresenter& mPresenter;
        std::shared_ptr<WorldLayer> mLayer;
        bool mAttached = false;

        explicit Impl(WorldPresenter& presenter)
            : mPresenter(presenter)
        {
        }
    };

    InteriorScene::InteriorScene(WorldPresenter& presenter, Resource::ResourceSystem& resources,
        const EsmLoader::CellContent& cell, const EsmLoader::Interior& interior, std::string_view normalMapPattern)
        : mImpl(std::make_unique<Impl>(presenter))
    {
        mImpl->mLayer = mImpl->mPresenter.prepareWorld(resources, cell, interior, normalMapPattern);
        if (!mImpl->mLayer)
            throw std::runtime_error("Failed to prepare interior scene");
        Log(Debug::Info) << "Prepared interior " << cell.mCellName << " with " << cell.mPlacements.size()
                         << " models and " << interior.mLights.size() << " lights";
    }

    void InteriorScene::drawCollision(const Physics::Scene& scene)
    {
        mImpl->mLayer->drawCollision(scene);
    }

    void InteriorScene::setActors(std::shared_ptr<Render::SceneSource> actors)
    {
        mImpl->mLayer->setActors(std::move(actors));
    }

    void InteriorScene::attach()
    {
        if (mImpl->mAttached)
            throw std::logic_error("Interior scene already attached");
        mImpl->mPresenter.showWorld(mImpl->mLayer);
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
