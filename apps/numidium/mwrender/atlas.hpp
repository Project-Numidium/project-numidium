#pragma once

#include <components/sqlite3/db.hpp>

#include <chrono>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace Render
{
    struct Image;
}

namespace MWRender
{
    class GlobalMap;

    // Client exploration belongs to one character in one world. Only dirty tiles
    // are queued, so unloading the scene does not discard pending exploration.
    class Atlas
    {
    public:
        struct Note
        {
            double mX, mY;
            std::string mText;
        };

        explicit Atlas(const std::filesystem::path& path);
        void restore(GlobalMap& map);
        void visit(int x, int y, const std::string& name);
        const auto& locations() const { return mLocations; }
        void explored() { mWorldDirty = true; }
        void restoreTile(const std::string& key, Render::Image& image);
        void changeTile(const std::string& key, const Render::Image& image);
        void flush(GlobalMap& map, bool force);
        std::vector<Note> notes(std::string_view layer) const;
        void setNote(std::string_view layer, double x, double y, std::string_view text);

    private:
        std::filesystem::path mPath;
        Sqlite3::Db mDb;
        std::map<std::pair<int, int>, std::string> mNewLocations;
        std::map<std::tuple<std::string, double, double>, std::string> mNotes;
        std::map<std::pair<int, int>, std::string> mLocations;
        std::map<std::string, std::vector<std::byte>> mPending;
        bool mNew = false;
        bool mWorldDirty = false;
        std::chrono::steady_clock::time_point mNextEncode{};
    };
}
