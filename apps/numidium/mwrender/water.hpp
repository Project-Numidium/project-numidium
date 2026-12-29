#ifndef NUMIDIUM_MWRENDER_WATER_H
#define NUMIDIUM_MWRENDER_WATER_H

#include <components/misc/vector.hpp>
#include <memory>
#include <vector>

#include <components/render/texture.hpp>

#include <components/vfs/pathutil.hpp>

namespace Resource
{
    class ResourceSystem;
}

namespace MWWorld
{
    class CellStore;
    class Ptr;
}

namespace MWRender
{
    class RippleSimulation;
    struct ExteriorFrame;

    class Water
    {
        std::unique_ptr<RippleSimulation> mSimulation;
        std::vector<Render::TexturePtr> mFrames;
        bool mEnabled = true;
        bool mToggled = true;
        float mTop = 0;
        float mFrameRate = 0;

    public:
        explicit Water(Resource::ResourceSystem& resources);
        ~Water();

        void listAssetsToPreload(std::vector<VFS::Path::Normalized>& textures);

        void setEnabled(bool enabled);

        bool toggle();

        bool isVisible() const { return mEnabled && mToggled; }

        bool isUnderwater(const Misc::Vec3f& pos) const;

        /// adds an emitter, position will be tracked automatically using its scene node
        void addEmitter(const MWWorld::Ptr& ptr, float scale = 1.f, float force = 1.f);
        void removeEmitter(const MWWorld::Ptr& ptr);
        void updateEmitterPtr(const MWWorld::Ptr& old, const MWWorld::Ptr& ptr);
        void emitRipple(const Misc::Vec3f& pos);

        void removeCell(const MWWorld::CellStore* store); ///< remove all emitters in this cell

        void clearRipples();

        void setHeight(const float height);

        void update(float dt, bool paused);

        void describeSurface(ExteriorFrame& frame) const;
        float getHeight() const { return mTop; }
    };

}

#endif
