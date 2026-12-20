#include "atlas.hpp"
#include "globalmap.hpp"

#include <components/esm3/globalmap.hpp>
#include <components/persistence/database.hpp>
#include <components/persistence/query.hpp>
#include <components/sqlite3/transaction.hpp>

#include <osg/Image>

#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace MWRender
{
    using Persistence::Query;

    Atlas::Atlas(const std::filesystem::path& path)
    {
        std::filesystem::create_directories(path.parent_path());
        mDb = Persistence::openDatabase(path);
        Persistence::executeSql(*mDb,
            "CREATE TABLE IF NOT EXISTS tile(id TEXT PRIMARY KEY, fog BLOB);"
            "CREATE TABLE IF NOT EXISTS overlay(id INTEGER PRIMARY KEY, x1 INTEGER,x2 INTEGER,y1 INTEGER,y2 INTEGER,png BLOB);"
            "CREATE TABLE IF NOT EXISTS location(x INTEGER,y INTEGER,name TEXT,PRIMARY KEY(x,y));"
            "CREATE TABLE IF NOT EXISTS note(layer TEXT,x REAL,y REAL,body TEXT,PRIMARY KEY(layer,x,y));");
    }

    void Atlas::restore(GlobalMap& map)
    {
        Sqlite3::Statement locations(*mDb, Query{ "SELECT x,y,name FROM location" });
        Sqlite3::prepare(*mDb, locations);
        while (Sqlite3::executeStep(*mDb, locations))
        {
            std::int64_t x, y;
            std::string name;
            auto values = std::tie(x, y, name);
            Sqlite3::getColumns(*mDb, *locations.mHandle, values);
            mLocations[{ static_cast<int>(x), static_cast<int>(y) }] = std::move(name);
        }
        Sqlite3::Statement world(*mDb, Query{ "SELECT x1,x2,y1,y2,png FROM overlay WHERE id=1" });
        Sqlite3::prepare(*mDb, world);
        if (!Sqlite3::executeStep(*mDb, world))
            return;
        ESM::GlobalMap saved;
        auto& b = saved.mBounds;
        std::vector<std::byte> bytes;
        auto values = std::tie(b.mMinX, b.mMaxX, b.mMinY, b.mMaxY, bytes);
        Sqlite3::getColumns(*mDb, *world.mHandle, values);
        saved.mImageData.resize(bytes.size());
        std::memcpy(saved.mImageData.data(), bytes.data(), bytes.size());
        map.read(saved);
    }

    void Atlas::visit(int x, int y, const std::string& name)
    {
        if (mLocations.emplace(std::pair{ x, y }, name).second)
            Persistence::writeRow(*mDb, "INSERT OR REPLACE INTO location VALUES(?,?,?)", x, y, name);
    }

    void Atlas::restoreTile(const std::string& key, osg::Image& image)
    {
        std::vector<std::byte> saved;
        if (const auto pending = mPending.find(key); pending != mPending.end())
            saved = pending->second;
        else
        {
            Sqlite3::Statement query(*mDb, Query{ "SELECT fog FROM tile WHERE id=?" });
            Sqlite3::prepare(*mDb, query, key);
            if (!Sqlite3::executeStep(*mDb, query))
                return;
            Sqlite3::getRow(*mDb, *query.mHandle, saved);
        }
        if (saved.size() != image.getTotalSizeInBytes())
            return;
        for (std::size_t i = 3; i < saved.size(); i += 4)
            image.data()[i] = std::min(image.data()[i], std::to_integer<unsigned char>(saved[i]));
        image.dirty();
    }

    void Atlas::changeTile(const std::string& key, const osg::Image& image)
    {
        auto& bytes = mPending[key];
        bytes.resize(image.getTotalSizeInBytes());
        std::memcpy(bytes.data(), image.data(), bytes.size());
    }

    void Atlas::flush(GlobalMap& map, bool force)
    {
        const auto now = std::chrono::steady_clock::now();
        const bool encoding = map.writingPng();
        if (!force && (encoding ? !map.pngReady() : now < mNextWrite))
            return;

        // A new exploration can arrive while the worker owns an older snapshot.
        // Never snapshot an overlay still waiting for its GPU copy.
        const bool snapshot = mWorldDirty && !map.overlayPending();
        if (!encoding && !snapshot && mPending.empty())
            return;
        if (!encoding && snapshot && !force)
        {
            map.asyncWritePng();
            mWorldDirty = false;
            return;
        }

        mNextWrite = now + std::chrono::seconds(5);
        ESM::GlobalMap saved;
        const bool saveWorld = encoding || snapshot;
        const bool refresh = force && snapshot;
        const bool keepDirty = mWorldDirty && !refresh;
        if (saveWorld)
        {
            // Leave the overlay dirty on encode or transaction failure. Only a forced
            // flush may wait or need to replace a stale snapshot before teardown.
            mWorldDirty = true;
            map.write(saved, refresh);
            if (saved.mImageData.empty())
                throw std::runtime_error("Empty exploration map PNG");
        }

        Sqlite3::Transaction transaction(*mDb);
        for (const auto& [id, bytes] : mPending)
            Persistence::writeRow(*mDb, "INSERT OR REPLACE INTO tile VALUES(?,?)", id, bytes);
        if (saveWorld)
        {
            const auto& b = saved.mBounds;
            std::vector<std::byte> bytes(saved.mImageData.size());
            std::memcpy(bytes.data(), saved.mImageData.data(), bytes.size());
            Persistence::writeRow(*mDb, "INSERT OR REPLACE INTO overlay VALUES(1,?,?,?,?,?)",
                b.mMinX, b.mMaxX, b.mMinY, b.mMaxY, bytes);
        }
        transaction.commit();
        mPending.clear();
        mWorldDirty = keepDirty;
    }

    std::vector<Atlas::Note> Atlas::notes(std::string_view layer) const
    {
        std::vector<Note> result;
        Sqlite3::Statement query(*mDb, Query{ "SELECT x,y,body FROM note WHERE layer=?" });
        Sqlite3::prepare(*mDb, query, layer);
        while (Sqlite3::executeStep(*mDb, query))
        {
            auto& note = result.emplace_back();
            auto fields = std::tie(note.mX, note.mY, note.mText);
            Sqlite3::getColumns(*mDb, *query.mHandle, fields);
        }
        return result;
    }

    void Atlas::setNote(std::string_view layer, double x, double y, std::string_view text)
    {
        if (text.empty())
        {
            Sqlite3::Statement erase(*mDb, Query{ "DELETE FROM note WHERE layer=? AND x=? AND y=?" });
            Sqlite3::execute(*mDb, erase, layer, x, y);
        }
        else
            Persistence::writeRow(*mDb, "INSERT OR REPLACE INTO note VALUES(?,?,?,?)", layer, x, y, text);
    }
}
