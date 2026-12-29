#pragma once

#include <chrono>
#include <components/misc/vector.hpp>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>

namespace MWWorld { class Cell; }
namespace SceneUtil { class WorkQueue; }

namespace MWRender
{
    class LocalMap;
    class GlobalMap;
    class Atlas;

    // A session's map textures and coordinate transforms, independent of any view.
    class MapRenderer
    {
    public:
        MapRenderer(LocalMap& local, std::shared_ptr<SceneUtil::WorkQueue> queue);
        ~MapRenderer();

        void openAtlas(const std::filesystem::path& file, bool multiplayer);
        void saveAtlas() { flush(true); }
        void configure(std::string_view palette, int pixelsPerCell);
        void clear();
        void setCell(const MWWorld::Cell& cell);
        void update(Misc::Vec2f position, Misc::Vec2f direction);
        void explore(int x, int y);
        void visit(int x, int y, const std::string& name);
        void toggleFog() { mFog = !mFog; }

        const MWWorld::Cell* activeCell() const { return mCell; }
        const Misc::Vec2f& playerPosition() const { return mPosition; }
        const Misc::Vec2f& direction() const { return mDirection; }
        bool fogEnabled() const { return mFog; }
        unsigned mapRevision() const { return mRevision; }
        Atlas* atlas() const { return mAtlas.get(); }
        LocalMap& localMap() const { return mLocal; }
        GlobalMap* worldMap() const { return mWorld.get(); }

    private:
        void flush(bool force);
        LocalMap& mLocal;
        std::shared_ptr<SceneUtil::WorkQueue> mQueue;
        std::unique_ptr<GlobalMap> mWorld;
        std::unique_ptr<Atlas> mAtlas;
        const MWWorld::Cell* mCell = nullptr;
        Misc::Vec2f mPosition;
        Misc::Vec2f mDirection;
        unsigned mRevision = 0;
        bool mFog = true;
        bool mMultiplayer = false;
        std::chrono::steady_clock::time_point mNextSave{};
    };
}
