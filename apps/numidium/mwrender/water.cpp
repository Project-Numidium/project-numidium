#include "water.hpp"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

#include <osg/Image>

#include <components/sceneutil/textureimage.hpp>
#include <components/fallback/fallback.hpp>
#include <components/misc/constants.hpp>
#include <components/resource/imagemanager.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/settings/values.hpp>

#include "interiorscene.hpp"
#include "ripplesimulation.hpp"

namespace MWRender
{
    Water::Water(Resource::ResourceSystem& resources)
        : mSimulation(std::make_unique<RippleSimulation>())
        , mFrameRate(Fallback::Map::getFloat("Water_SurfaceFPS"))
    {
        std::vector<VFS::Path::Normalized> paths;
        listAssetsToPreload(paths);
        for (const auto& path : paths)
            mFrames.push_back(SceneUtil::textureImage(resources.getImageManager()->getImage(path)));
    }

    Water::~Water() = default;

    void Water::describeSurface(ExteriorFrame& frame) const
    {
        frame.mVisibleWater = isVisible();
        frame.mWaterHeight = mTop;
        frame.mRipples = mSimulation->impulses();
        if (!frame.mVisibleWater || Settings::water().mShader || mFrames.empty())
            return;

        const double ticks = std::max(0.0, frame.mTime * mFrameRate);
        const auto index = static_cast<std::size_t>(std::fmod(ticks, static_cast<double>(mFrames.size())));
        frame.mSurface = mFrames[index].get();
        frame.mSurfaceAlpha = Fallback::Map::getFloat("Water_World_Alpha");
        frame.mSurfaceScale = 900.f / (Constants::CellSizeInUnits * 150);
    }

    void Water::listAssetsToPreload(std::vector<VFS::Path::Normalized>& textures)
    {
        const int frameCount = std::clamp(Fallback::Map::getInt("Water_SurfaceFrameCount"), 0, 320);
        std::string_view texture = Fallback::Map::getString("Water_SurfaceTexture");
        for (int i = 0; i < frameCount; ++i)
        {
            std::ostringstream texname;
            texname << "textures/water/" << texture << std::setw(2) << std::setfill('0') << i << ".dds";
            textures.emplace_back(texname.str());
        }
    }

    void Water::setEnabled(bool enabled)
    {
        mEnabled = enabled;
        if (!isVisible())
            clearRipples();
    }

    void Water::setHeight(float height)
    {
        mTop = height;
        mSimulation->setWaterHeight(height);
    }

    void Water::update(float dt, bool paused)
    {
        if (!paused && isVisible())
            mSimulation->update(dt);
    }

    bool Water::toggle()
    {
        mToggled = !mToggled;
        if (!isVisible())
            clearRipples();
        return mToggled;
    }

    bool Water::isUnderwater(const osg::Vec3f& pos) const
    {
        return pos.z() < mTop && mToggled && mEnabled;
    }

    void Water::addEmitter(const MWWorld::Ptr& ptr, float scale, float force)
    {
        mSimulation->addEmitter(ptr, scale, force);
    }

    void Water::removeEmitter(const MWWorld::Ptr& ptr)
    {
        mSimulation->removeEmitter(ptr);
    }

    void Water::updateEmitterPtr(const MWWorld::Ptr& old, const MWWorld::Ptr& ptr)
    {
        mSimulation->updateEmitterPtr(old, ptr);
    }

    void Water::emitRipple(const osg::Vec3f& pos)
    {
        mSimulation->emitRipple(pos);
    }

    void Water::removeCell(const MWWorld::CellStore* store)
    {
        mSimulation->removeCell(store);
    }

    void Water::clearRipples()
    {
        mSimulation->clear();
    }
}
