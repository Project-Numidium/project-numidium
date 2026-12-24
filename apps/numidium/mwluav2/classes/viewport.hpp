#pragma once

#include "../../mwrender/characterpreview.hpp"
#include "../datatypes/imageresource.hpp"
#include "scenenode.hpp"

namespace LuaV2
{
    struct Viewport : LiveImage
    {
        Viewport();
        void prepare() override;
        void destroy() override;
        void resize(int width, int height);
        void tick(double dt) override;
        void invalidate() { mDirty = true; }

        MWRender::ViewSettings mView;
        std::unique_ptr<MWRender::PreviewScene> mScene;
        std::vector<std::shared_ptr<SceneNode>> mNodes;
        SceneNode* mPlayer = nullptr;
        bool mDirty = true;
        bool mRefreshActor = true;
        unsigned mHiddenSlots = 0;
        double mTime = 0;
        bool mAnimated = false;
        bool mAdvance = false;
        bool mDestroyed = false;
    };

    void registerViewport(lua_State* lua);
    void pushViewport(lua_State* lua, const std::shared_ptr<Viewport>& viewport);
}
